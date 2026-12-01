/**
 * @file symtab.cc
 * @brief Object lifecycle and scene-global support routines.
 *
 * Object copy and delete, the scene bin tree, and ini loading.
 * Named definitions are in symtab2.cc.
 *
  Polyray - MIT Licensed Revival
  Copyright (C) 1993-1996, Alexander Enzmann, All rights reserved.
  Copyright (C) 1999-2026, Clyde Meli, All rights reserved.

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation
files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy,
modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
Software.

THE SOFTWARE IS PROVIDED "AS IS", (C), WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE 
WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 */

#include <string>
#include <string_view>

#ifdef DEBUG_POINTERS
#include <unordered_set>
#endif
#include <gsl/gsl>

#include "defs3.h"

#define SI_NO_CONVERSION //for SimpleIni.h - no conversion
#include "SimpleIni.h"

#define IN_SYMTABC
#include "runtime_state.h"
#include "symtab.h"
#include "bound.h"
#include "particle.h"
#include "glyph.h"
#include "sweep.h"
#include "height.h"
#include "display.h"
#include "height.h"
#include "memory.h"
#include "io_ply.h"
#include "polynom.h"
#include "revolve.h"
#include "raw.h"
#include "eval.h"
#include "builder.h"
#include "csg.h"
#include "scan.h"
#include "texture.h"
#include "function.h"
#include "display.h"
#include "intersec.h"
#include "util.h"
#include "superq.h"
#include "sweep.h"
#include "subdiv.h"
#include "blob.h"
#include "box.h"
#include "bezier.h"
#include "cone.h"
#include "sphere.h"
#include "disc.h"
#include "cylinder.h"
#include "glyph.h"
#include "gridded.h"
#include "hypertex.h"
#include "light.h"
#include "parabola.h"
#include "parametr.h"
#include "poly.h"
#include "torus.h"
#include "tri.h"
#include "superq.h"
#include "factory.h"

#include "lex.yy.h"//for YY_BUFFER_STATE via Re-Flex
#include "enqueue.h"

using namespace openpolyray;

#ifdef DEBUG_POINTERS
namespace {
std::unordered_set<const Object*> g_deleted_objects;
}
#endif


#ifdef DEBUG_POINTERS
/** @brief Start a new lifetime at an address that may already have been deleted.
 *  @param address Object address to remove from the deleted-object set.
 */
void Register_Object_Allocation(const void* address)
{
    g_deleted_objects.erase(static_cast<const Object*>(address));
}
#endif

void CallSpecificDeleteObj(Object& obj);

DrawNode *Draw_Commands = nullptr;





/* Particle variables */
Particle *CurrentParticle = nullptr;
Particle *Particles = nullptr;
ParticleObject *ParticleObjects = nullptr;

/* Clipping variables */
Poly_box pbox;
Window win;
Vec ViewVec;


/* Use this define to print each function name as it is entered */
/* #define DEBUG_FN_CALLS */
/**
 * @brief Compare a string view with the upper-case form of a string.
 * @param str1 Left-hand string view.
 * @param str2 Right-hand string. Compared after conversion to upper case.
 * @return Negative, zero, or positive, as std::string_view::compare.
 */
int istrcmp(std::string_view str1, const std::string& str2)
{
    
    return str1.compare(ToUpperString(str2));
}


/**
 * @brief Initialize a substitution/evaluation context with default vectors.
 * @param subst Substitution context to reset.
 */
void reset_subst(SUBST_PTR subst)
{
   /* Set default values for the evaluation structure */
   MakeVector(0, 0, 0, subst->U);
   MakeVector(0, 0, 0, subst->UT);
   MakeVector(0, 0, 0, subst->P);
   MakeVector(0, 0, 0, subst->PT);
   MakeVector(0, 0, 0, subst->W);
   MakeVector(1, 0, 0, subst->N);
   MakeVector(0, 0, 0, subst->I);
}


/**
 * @brief Push an object pointer onto the object stack.
 * @param stack Existing stack head.
 * @param obj Object to push.
 * @return New stack head.
 */
ostackptr push_object(ostackptr stack, Object *obj)
{
   ostackptr node = FactoryObject_stack();

   if (node == nullptr)
      serror("Failed to allocate a node on the object stack\n");
   node->element = obj;
   node->next = stack;
   return node;
}

/**
 * @brief Pop the top object pointer from the object stack.
 * @param stack Pointer to the stack head. Set to the following node.
 * @return Popped object pointer.
 */
Object *pop_object(ostackptr *stack)
{
   ostackptr node = *stack;
   Object *obj = node->element;
   *stack = node->next;
   delete node;

   return obj;
}

#if 0
/** @brief Free all expression-node fields of a Special_Surface and then delete it.
 *
 *  Each NODE_PTR field is released via deallocate_node(); the struct itself
 *  is freed with @c delete.
 *  @param surf  Special_Surface to destroy; must not be nullptr.
 */
static void
deallocate_surface(Special_Surface *surf)
{
   if (surf == nullptr)
      return;

   deallocate_node(surf->body_color);
   deallocate_node(surf->normal);
   deallocate_node(surf->position);
   deallocate_node(surf->Ka_color);
   deallocate_node(surf->Ka_scale);
   deallocate_node(surf->Kb_power);
   deallocate_node(surf->Kd_color);
   deallocate_node(surf->Kd_scale);
   deallocate_node(surf->Ks_color);
   deallocate_node(surf->Ks_scale);
   deallocate_node(surf->Kr_color);
   deallocate_node(surf->Kr_scale);
   deallocate_node(surf->Kt_color);
   deallocate_node(surf->Kt_scale);
   deallocate_node(surf->ior);
   deallocate_node(surf->D_angle);
   deallocate_node(surf->Position_fn);
   deallocate_node(surf->Pos_scale);
   deallocate_node(surf->Lookup_fn);
   deallocate_node(surf->Turbulence);
   deallocate_node(surf->Octaves);
   deallocate_node(surf->Frequency);
   deallocate_node(surf->Phase);
   deallocate_node(surf->Bump_scale);
   deallocate_cmap_node(surf->map);
   delete surf;
}
#endif



/**
 * @brief Initialize the object lists and depth limits of a scene bin tree.
 * @param root Tree instance to initialize.
 */
void Initialize_BinTree(BinTree& root)
{
   root.slab_root = nullptr;
   root.members.list = nullptr;
   root.members.count = 0;
   root.csgprims.list = nullptr;
   root.csgprims.count = 0;
   root.polyprims.list = nullptr;
   root.polyprims.count = 0;
   root.eyeprims.list = nullptr;
   root.eyeprims.count = 0;
   root.lights.list = nullptr;
   root.lights.count = 0;
   root.MaxDepth = 64;
   root.MaxListLength = 4;
}
/**
 * @brief Clear UV checking when an object uses the default unbounded UV range.
 * @param obj Non-null object whose shading flags and UV bounds are inspected.
 * @return No return value.
 */
static void ResetShadingQualityFlag(gsl::not_null<Object*> obj)
{
  if (obj->o_sflag & UV_CHECK &&
               obj->o_uv_bounds[0] == -py::PLY_HUGE &&
               obj->o_uv_bounds[1] == py::PLY_HUGE &&
               obj->o_uv_bounds[2] == -py::PLY_HUGE &&
               obj->o_uv_bounds[3] == py::PLY_HUGE)
               /* We are working with the default bounds - no need to do any
                  intersection tests on the actual values */
               obj->o_sflag ^= UV_CHECK;
}

static void ClearUnusedShadeFlags(Object& obj)
{
   if (obj.o_type == ShapeType::Composite ||
       obj.o_type == ShapeType::Polygon) {
       return;
   }

   Texture *text;
   Surface *surf;
   Special_Surface *spec_surf;
   Object *tobj;

   /* First see if we can tweak the shading flags to improve speed during
      rendering. */
   for (tobj = &obj, text = obj.o_texture;
       text != nullptr && tobj != nullptr;
       tobj = tobj->o_parent)
       text = tobj->o_texture;
   if (text == nullptr)
       return;//early return
   if (text->type == ShapeType::Special) {
       spec_surf = (Special_Surface*)(text->data);
       if ((spec_surf->Kr_scale == nullptr) && (obj.o_sflag & REFLECT_CHECK))
           obj.o_sflag ^= REFLECT_CHECK;
   }
   else if (text->type == ShapeType::Plain) {
       surf = (Surface*)(text->data);
       if ((surf->Kt_scale == 0.0 || (surf->Kt_color[0] == 0.0 &&
           surf->Kt_color[1] == 0.0 &&
           surf->Kt_color[2] == 0.0)) &&
           (obj.o_sflag & TRANSMIT_CHECK))
           obj.o_sflag ^= TRANSMIT_CHECK;
       if ((surf->Kr_scale == 0.0 || (surf->Kr_color[0] == 0.0 &&
           surf->Kr_color[1] == 0.0 &&
           surf->Kr_color[2] == 0.0)) &&
           (obj.o_sflag & REFLECT_CHECK))
           obj.o_sflag ^= REFLECT_CHECK;
       /* We are guaranteed that this texture is opaque.  Reset the
         shading quality flag for this object */
       ResetShadingQualityFlag(&obj);
   }
}


static void CreateTempBinTree(BinTree& temp_root, Object& obj)
{
    Initialize_BinTree(temp_root);
    obj.o_procs->render(nullptr, &temp_root, &obj);
    int OldOptim = RuntimeState::settings.Optimizer;
    RuntimeState::settings.Optimizer = 1;
    BuildBoundingSlabs(temp_root);//old code &
    RuntimeState::settings.Optimizer = OldOptim;
}

static void addslabbedtoglobal(BinTree& root, BinTree& temp_root,
 gsl::not_null<Object*> obj)
{
    root.members.list = push_object(root.members.list,
                                       temp_root.slab_root);//returns ostackptr
    root.members.count++;
    while (temp_root.members.list != nullptr)
      pop_object(&temp_root.members.list);
    root.polyprims.list = push_object(root.polyprims.list, obj);
    ++root.polyprims.count;
}
/**
 * @brief Add an object to the scene tree, handling CSG/mesh conversion cases.
 * @param root Destination scene tree.
 * @param obj Object to classify and insert.
 */
void Add_To_BinTree(BinTree& root, gsl::not_null<Object*> obj)
{

   BinTree temp_root;
   Object *tobj;
   int displace_flag;

   ClearUnusedShadeFlags(*obj);

   for (tobj=obj,displace_flag=0;tobj!=nullptr&&!displace_flag;tobj=tobj->o_parent)
      if (tobj->o_displace != nullptr)
         displace_flag = 1;

   if (obj->o_type == ShapeType::Csg) {
      set_parent_ptrs((csgnodeptr)obj->o_data, nullptr, obj, obj->o_trans, &obj->o_bnd);
      instantiate_csg(&root, (csgnodeptr)obj->o_data, displace_flag);
      root.csgprims.list = push_object(root.csgprims.list, obj);
      ++root.csgprims.count;
      }
   else if ((RuntimeState::settings.Render_Method == rmode::RAY_TRACING ||
             ((RuntimeState::settings.Render_Method == rmode::SCAN_CONVERSION) &&
              (RuntimeState::scene.Global_Shade_Flag &
               (SHADOW_CHECK | REFLECT_CHECK | TRANSMIT_CHECK)))) &&
            (displace_flag ||
             obj->o_type == ShapeType::Bezier ||
             obj->o_type == ShapeType::Nurb ||
             obj->o_type == ShapeType::Parametric)) {
      rmode old_method = RuntimeState::settings.Render_Method;
      RuntimeState::settings.Render_Method = rmode::MESH_CONVERSION;

      /* Create a temporary BinTree to hold the polygons as they are
         made by the scan converter */
      CreateTempBinTree(temp_root, *obj);

      /* Now add the slabbed patch pieces to the global set of objects */
      if (temp_root.slab_root == nullptr)
         serror("Failed to add triangulated object to bintree");

      addslabbedtoglobal(root, temp_root, obj);
      RuntimeState::settings.Render_Method = old_method;
      }
   else {
      root.members.list = push_object(root.members.list, obj);
      root.members.count++;
      }
}

/** @brief Delete an object's type-specific payload.
 *
 *  Unhandled types fall through to GenericDelete().
 *  @param obj Object whose o_type selects the deleter.
 */
void CallSpecificDeleteObj(Object& obj)
{
    switch (obj.o_type)
    {
        case ShapeType::Blob:
            BlobDelete(&obj);
            break;
        case ShapeType::Box:
            BoxDelete(&obj);
            break;
        case ShapeType::Bezier:
            BezierDelete(&obj);
            break;
        case ShapeType::Cone:
            ConeDelete(&obj);
            break;
        case ShapeType::Sphere:
            SphereDelete(&obj);
            break;
        case ShapeType::Csg:
            CSGDelete(&obj);
            break;
        case ShapeType::Cylinder:
            CylinderDelete(&obj);
            break;
        case ShapeType::Cyl_Height_Field:
            HeightDelete(&obj);
            break;
        case ShapeType::Disc:
            DiscDelete(&obj);
            break;
        case ShapeType::Function:
            FunctionDelete(&obj);
            break;
        case ShapeType::Glyph:
            GlyphDelete(&obj);
            break;
        case ShapeType::Gridded:
            GridDelete(&obj);
            break;
        case ShapeType::Height_Field:
            HeightDelete(&obj);
            break;
        case ShapeType::Hypertexture:
            HypertextureDelete(&obj);
            break;
        case ShapeType::Nurb:
            NurbDelete(&obj);
            break;
        case ShapeType::Parabola:
            ParabolaDelete(&obj);
            break;
        case ShapeType::Parametric:
            ParametricDelete(&obj);
            break;
        case ShapeType::Poly:
            PolyDelete(&obj);
            break;
        case ShapeType::Polynomial:
            PolynomialDelete(&obj);
            break;
        case ShapeType::Raw_Triangles:
            RawDelete(&obj);
            break;
        case ShapeType::Revolve:
            RevolveDelete(&obj);
            break;
        case ShapeType::Sph_Height_Field:
            HeightDelete(&obj);
            break;
        case ShapeType::SuperQ:
            SuperQDelete(&obj);
            break;
        case ShapeType::Sweep:
            SweepDelete(&obj);
            break;
        case ShapeType::Torus:
            TorusDelete(&obj);
            break;
        case ShapeType::Tri:
            TriDelete(&obj);
            break;
        case ShapeType::Light:
            LightDelete(&obj);
            break;
        default:
            // Fallback for any unhandled or legacy types (e.g. during transition)
            GenericDelete(&obj);
            break;
    }
}
/**
 * @brief Release the object lists in a scene bin tree.
 *
 *  A bounding slab is deleted once and its members are only unlinked.
 *  Otherwise members are deleted, except lights. Eye entries are unlinked.
 *  Polygon, CSG, and light lists are deleted. The BinTree itself is not freed.
 *  @param root Tree to clear. Must not be nullptr.
 */
void Delete_BinTree(BinTree *root)
{
   ostackptr objs;
   //Object *obj;

   if (root->slab_root != nullptr) {
      Delete_Object(root->slab_root);
      root->slab_root = nullptr;

      /* Delete the entire list of primitives, excluding any
         that are part of a CSG object */
      objs = root->members.list;
      while (objs != nullptr)
         Object *obj = pop_object(&objs);
      }
   else {
      objs = root->members.list;
      while (objs != nullptr) {
         Object *obj = pop_object(&objs);
         if (obj->o_type != ShapeType::Light)
            Delete_Object(obj);
         }
      }
   root->members.list = nullptr;
   root->members.count = 0;

   /* Delete the list of object bounds that contain the eye */
   objs = root->eyeprims.list;
   while (objs != nullptr)
      Object *obj = pop_object(&objs);
   root->eyeprims.list = nullptr;
   root->eyeprims.count = 0;


   /* Delete all polygon objects */
   objs = root->polyprims.list;
   while (objs != nullptr) {
      Object *obj = pop_object(&objs);
      Delete_Object(obj);
      }
   root->polyprims.list = nullptr;
   root->polyprims.count = 0;

   /* Delete all CSG objects */
   objs = root->csgprims.list;
   while (objs != nullptr) {
      Object *obj = pop_object(&objs);
      Delete_Object(obj);
      }
   root->csgprims.list = nullptr;
   root->csgprims.count = 0;

   /* Delete all light objects */
   objs = root->lights.list;
   while (objs != nullptr) {
      Object *obj = pop_object(&objs);
      Delete_Object(obj);
      }
   root->lights.list = nullptr;
   root->lights.count = 0;

}

/**
 * @brief Free dynamic resources associated with an object.
 * @param obj Object to deallocate.
 */
void Delete_Object(Object* obj)
{

    if (obj == nullptr) return;//cm
#ifdef DEBUG_POINTERS
    if (g_deleted_objects.find(obj) != g_deleted_objects.end()) {
        smessage("Delete_Object: duplicate delete attempt for object=%p\n", (void*)obj);
        return;
    }
#endif

    /* Be careful if this is an object generated by the bounding routines */
    if (obj->o_type == ShapeType::Composite) {
        auto* composite = static_cast<CompositeObject*>(obj);
        if (composite->c_lbnd != nullptr) {
            polyray_free(composite->c_lbnd);
            composite->c_lbnd = nullptr;
        }
#ifdef DEBUG_POINTERS
        obj->o_data = nullptr;
        obj->o_texture = nullptr;
        obj->o_trans = nullptr;
        obj->o_displace = nullptr;
        obj->o_vertices = nullptr;
        obj->o_procs = nullptr;
        obj->o_type = ShapeType::Null;
        g_deleted_objects.insert(obj);
#endif
        delete composite;
    }
    else if (obj->o_type == ShapeType::Polygon) {
#ifdef DEBUG_POINTERS
        g_deleted_objects.insert(obj);
        obj->o_type = ShapeType::Null;
#endif
        polyray_free(obj);
    }
    else {
        /* Delete any memory specific to this object */
#ifdef DEBUG
        smessage("type of obj is %d\n", std::to_underlying(obj->o_type));
#endif
        if (obj->o_type != ShapeType::Null) {
            if (obj->o_copy == 0 && obj->o_procs != nullptr && obj->o_procs->del != nullptr)
                CallSpecificDeleteObj(*obj);// (obj->o_procs->del)(obj);
        }
#ifdef DEBUG_POINTERS
        obj->o_data = nullptr;
#endif

#ifdef DEBUG
        smessage("cpoint2\n");
#endif
        /* Delete any memory used for this objects texture description */
        if (obj->o_texture != nullptr) {
            TextureDelete(obj->o_texture);
#ifdef DEBUG_POINTERS
            obj->o_texture = nullptr;
#endif
        }

        /* Delete any memory associated with this objects transformation */
        if (obj->o_trans != nullptr) {
            delete obj->o_trans;
#ifdef DEBUG_POINTERS
            obj->o_trans = nullptr;
#endif
        }

        /* Deallocate displacement information */
        deallocate_node(obj->o_displace);
#ifdef DEBUG_POINTERS
        obj->o_displace = nullptr;
#endif

        /* Deallocate any triangle information */
        if (obj->o_vertices != nullptr &&
            (obj->o_type != ShapeType::Raw_Triangles || obj->o_copy == 0)) {
            polyray_free(obj->o_vertices->V);
            if (obj->o_vertices->N != nullptr)
                polyray_free(obj->o_vertices->N);
            if (obj->o_vertices->U != nullptr)
                polyray_free(obj->o_vertices->U);
            polyray_free(obj->o_vertices);
#ifdef DEBUG_POINTERS
            obj->o_vertices = nullptr;
#endif
        }

        /* Free the memory used by this object */
#ifdef DEBUG_POINTERS
        smessage("type of obj is %d\n", std::to_underlying(obj->o_type));
#endif
        const auto object_type = obj->o_type;
#ifdef DEBUG_POINTERS
        obj->o_procs = nullptr;
        obj->o_type = ShapeType::Null;
        g_deleted_objects.insert(obj);
#endif
        if (object_type > ShapeType::Null) {
            delete obj;
        }
    }

}

/**
 * @brief Perform a deep copy of object state and owned substructures.
 * @param start_obj Source object.
 * @param result_obj Destination object.
 */
void Copy_Object(Object* start_obj, Object& result_obj)
{
   /* Just in case, perform a type check on this thing to see if it
      really is an object. */
   Expects(start_obj != nullptr);
   Expects(std::to_underlying(start_obj->o_type) >= FIRST_OBJECT_TYPE && 
           std::to_underlying(start_obj->o_type) <= LAST_OBJECT_TYPE);

   result_obj = *start_obj;

   // Copy object specific information
   start_obj->o_procs->copy(start_obj, &result_obj);

   // Copy the texture characteristics 
   if (start_obj->o_texture != nullptr) {
      result_obj.o_texture = FactoryTexture();
      TextureCopy(start_obj->o_texture, result_obj.o_texture);
      }

   // Copy any associated transformations 
   if (start_obj->o_trans != nullptr) {
      result_obj.o_trans = FactoryTransform().release();
      *result_obj.o_trans=*start_obj->o_trans;
      }

   /* Copy displacement expression */
   result_obj.o_displace = copy_node(start_obj->o_displace);
}

/**
 * @brief Generic object initializer when no type-specific setup is required.
 * @param obj Unused. Present for the object-procedure signature.
 * @return Always returns success (1).
 */
int GenericInitialize(Object *obj)
{
   return 1;
}

/**
 * @brief Generic copy handler for objects with no owned dynamic payload.
 * @param objin Source object.
 * @param objout Destination object.
 */
void GenericCopy(Object *objin, Object *objout)
{
   objout->o_copy = 1;
}

/**
 * @brief Generic deletion handler for object payload data.
 * @param obj Object whose payload may be deleted.
 */
void GenericDelete(Object *obj)
{
   if (obj->o_copy != 0 || obj->o_data == nullptr)
      return;

   /* Payload allocation:
      data allocated by
      Factory*Data() and must be destroyed with delete. */
   switch (obj->o_type) {
   case ShapeType::Sphere:
       delete static_cast<SphereData*>(obj->o_data);
       break;
   case ShapeType::Cone:
       delete static_cast<ConeData*>(obj->o_data);
       break;
   case ShapeType::Cylinder:
       delete static_cast<CylData*>(obj->o_data);
       break;
   case ShapeType::Disc:
       delete static_cast<DiscData*>(obj->o_data);
       break;
   case ShapeType::Torus:
       delete static_cast<TorusData*>(obj->o_data);
       break;
   case ShapeType::Parabola:
       delete static_cast<ParabolaData*>(obj->o_data);
       break;
   case ShapeType::SuperQ:
       delete static_cast<SuperQData*>(obj->o_data);
       break;
   case ShapeType::Tri:
       delete static_cast<TriData*>(obj->o_data);
       break;
   case ShapeType::Nurb:
       delete static_cast<NurbData*>(obj->o_data);
       break;
   case ShapeType::Bezier:
       delete static_cast<BezierData*>(obj->o_data);
       break;
   case ShapeType::Sweep:
       delete static_cast<SweepData*>(obj->o_data);
       break;
   case ShapeType::Box:
       delete static_cast<BoxData*>(obj->o_data);
       break;
   case ShapeType::Poly:
       delete static_cast<PolyData*>(obj->o_data);
       break;
   case ShapeType::Polynomial:
       delete static_cast<PolynomialData*>(obj->o_data);
       break;
   case ShapeType::Revolve:
       delete static_cast<RevolveData*>(obj->o_data);
       break;
   case ShapeType::Raw_Triangles:
       delete static_cast<RawData*>(obj->o_data);
       break;
   case ShapeType::Glyph:
       delete static_cast<GlyphData*>(obj->o_data);
       break;
   case ShapeType::Gridded:
       delete static_cast<GridData*>(obj->o_data);
       break;
   case ShapeType::Function:
       delete static_cast<FunctionData*>(obj->o_data);
       break;
   case ShapeType::Hypertexture:
       delete static_cast<HypertextureData*>(obj->o_data);
       break;
   case ShapeType::Parametric:
       delete static_cast<ParametricData*>(obj->o_data);
       break;
   case ShapeType::Height_Field:
   case ShapeType::Cyl_Height_Field:
   case ShapeType::Sph_Height_Field:
       delete static_cast<HeightData*>(obj->o_data);
       break;
   default:
         polyray_free(obj->o_data);
         break;
   }
   obj->o_data = nullptr;
}

/**
 * @brief Subdivide an object into uniform mesh primitives.
 * @param eye Active viewpoint.
 * @param Root Scene tree receiving generated primitives.
 * @param obj Object to subdivide.
 */
void GenericRender(Viewpoint *eye, BinTree *Root, Object *obj)
{
#if 0
   int u_steps, v_steps;

   if (obj->o_uv_bounds[0] == -PLY_HUGE) {
      /* u/v bounds weren't set - make the mesh adaptive to
         the screen size by setting the values of uv_steps. */
      u_steps = obj->o_uv_steps[0];
      v_steps = obj->o_uv_steps[1];

      /* Render the primitive */
      Adaptive_Subdivide(eye, Root, obj);

      /* Reset the u/v steps to their starting state */
      obj->o_uv_steps[0] = u_steps;
      obj->o_uv_steps[1] = v_steps;
      }
   else
#endif
      Uniform_Subdivide(eye, Root, obj);
}

/** @brief Emit a warning about an unrecognised or out-of-range ini-file value.
 *  @param line  Caller-supplied index. SimpleIni does not report the file line.
 *  @param key   The key whose value was invalid.
 */
static void
tools_error(int line, std::string_view key)
{
    std::string skey{ key };
    swarning("Bad initialization value for '" + skey + "', at line " +
       int2string(line) +"\n");
}

#include <SimpleIni.h>
#include <string>
#include <algorithm>

/** @brief Case-insensitive equality test.
 *  @param a Left-hand string.
 *  @param b Right-hand string.
 *  @return True when @p a and @p b have the same length and match ignoring case.
 */
bool iequals(const std::string& a, const std::string& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(),
        [](char ch1, char ch2) { return ::tolower(ch1) == ::tolower(ch2); });
}

/** @brief Load runtime defaults from polyray.ini in the data directory.
 *
 *  Reads keys in the default section. A missing file leaves the defaults
 *  in place.
 */
void LoadPolyrayIni() {
    RuntimeState::settings.check_colineartriangles = 0;

    CSimpleIniA ini;
    ini.SetUnicode();

    // Load the file (assumes PathFileOpencpp logic or direct path string is available)
    // If your framework requires PathFileOpencpp, you can read it into a string buffer first,
    // but typically SimpleIni can load directly via file path:
    std::string fullfilename = RuntimeState::POLYRAY_DAT + "\\polyray.ini";

    SI_Error rc = ini.LoadFile(fullfilename.c_str());
    if (rc < 0) {
        std::cout << "INI FILE LOCATION: " << fullfilename << "\n";
        swarning("NO POLYRAY.INI FILE FOUND!");
        return;
    }

    // Since SimpleIni loads the entire structure into memory, we query by key.
    // We can iterate through all keys in the default/global section ("").
    CSimpleIniA::TNamesDepend keys;
    ini.GetAllKeys("", keys);

    // Track a dummy line count if your error reporting absolutely requires it, 
    // though SimpleIni doesn't expose line numbers directly per key.
    int line_count = 0;

    for (const auto& entry : keys) {
        std::string key = entry.pItem;
        line_count++; // Approximation for tools_error context

        // Fetch the raw value string assigned to this key
        const char* raw_val = ini.GetValue("", key.c_str(), nullptr);
        if (!raw_val) continue;
        std::string val1(raw_val);

        // -----------------------------------------------------------------
        // 1. RENDERER SETTINGS
        // -----------------------------------------------------------------
        if (iequals(key, "error_log")) {
            SetMessageLog(raw_val);
        }
        else if (iequals(key, "renderer")) {
            if (iequals(val1, "ray_trace") || iequals(val1, "raytrace"))
                RuntimeState::settings.Render_Method = rmode::RAY_TRACING;
            else if (iequals(val1, "scan_convert"))
                RuntimeState::settings.Render_Method = rmode::SCAN_CONVERSION;
            else if (iequals(val1, "wire_frame") || iequals(val1, "wireframe"))
                RuntimeState::settings.Render_Method = rmode::WIRE_FRAME;
            else if (iequals(val1, "hidden_line"))
                RuntimeState::settings.Render_Method = rmode::HIDDEN_LINE;
            else if (iequals(val1, "gourad"))
                RuntimeState::settings.Render_Method = rmode::GOURAD_SHADE;
            else if (iequals(val1, "raw_triangles") || iequals(val1, "triangles"))
                RuntimeState::settings.Render_Method = rmode::RAW_TRIANGLES;
            else if (iequals(val1, "uv_triangles"))
                RuntimeState::settings.Render_Method = rmode::UV_TRIANGLES;
            else if (iequals(val1, "csg_triangles"))
                RuntimeState::settings.Render_Method = rmode::CSG_TRIANGLES;
            else
                tools_error(line_count, key.c_str());
        }
        // -----------------------------------------------------------------
        // 2. INTEGER & FLOATING POINT OPTIONS
        // -----------------------------------------------------------------
        else if (iequals(key, "max_level") || iequals(key, "max_trace_level") || iequals(key, "maxlevel")) {
            long val = ini.GetLongValue("", key.c_str(), 7);
            if (val < 1 || val >= 128) {
                serror("Maxlevel must be less than 128\n");
                RuntimeState::settings.maxlevel = 7;
            }
            else {
                RuntimeState::settings.maxlevel = static_cast<int>(val);
            }
        }
        else if (iequals(key, "display")) {
            if (iequals(val1, "none")) Global::Display_Flag = 0;
            else if (iequals(val1, "vga") || iequals(val1, "vga1")) Global::Display_Flag = 1;
            else if (iequals(val1, "vga2")) Global::Display_Flag = 2;
            else if (iequals(val1, "vga3")) Global::Display_Flag = 3;
            else if (iequals(val1, "vga4")) Global::Display_Flag = 4;
            else if (iequals(val1, "vga5")) Global::Display_Flag = 5;
            else if (iequals(val1, "hicolor") || iequals(val1, "hicolor1")) Global::Display_Flag = 6;
            else if (iequals(val1, "hicolor2")) Global::Display_Flag = 7;
            else if (iequals(val1, "hicolor3")) Global::Display_Flag = 8;
            else if (iequals(val1, "hicolor4")) Global::Display_Flag = 9;
            else if (iequals(val1, "hicolor5")) Global::Display_Flag = 10;
            else if (iequals(val1, "16bit1")) Global::Display_Flag = 11;
            else if (iequals(val1, "16bit2")) Global::Display_Flag = 12;
            else if (iequals(val1, "16bit3")) Global::Display_Flag = 13;
            else if (iequals(val1, "16bit4")) Global::Display_Flag = 14;
            else if (iequals(val1, "16bit5")) Global::Display_Flag = 15;
            else if (iequals(val1, "truecolor1")) Global::Display_Flag = 16;
            else if (iequals(val1, "truecolor2")) Global::Display_Flag = 17;
            else if (iequals(val1, "truecolor3")) Global::Display_Flag = 18;
            else if (iequals(val1, "truecolor4")) Global::Display_Flag = 19;
            else if (iequals(val1, "truecolor5")) Global::Display_Flag = 20;
            else if (iequals(val1, "4bit1")) Global::Display_Flag = 21;
            else if (iequals(val1, "4bit2")) Global::Display_Flag = 22;
            else tools_error(line_count, key.c_str());
        }
        else if (iequals(key, "pallette")) {
            if (iequals(val1, "grey") || iequals(val1, "greyscale") || iequals(val1, "gray") || iequals(val1, "grayscale"))
                Global::Pallette_Flag = 0;
            else if (iequals(val1, "884")) Global::Pallette_Flag = 1;
            else if (iequals(val1, "666")) Global::Pallette_Flag = 2;
            else if (iequals(val1, "4bit")) Global::Pallette_Flag = 3;
            else tools_error(line_count, key.c_str());
        }
        else if (iequals(key, "pallette_start")) {
            long temp = ini.GetLongValue("", key.c_str(), -1);
            if (temp < 0 || temp > 240) {
                swarning("First entry of pallette must be between 0 and 240\n");
            }
            else {
                Global::Pallette_Start = static_cast<int>(temp);
            }
        }
        else if (iequals(key, "antialias")) {
            if (iequals(val1, "none")) RuntimeState::settings.antialias = 0;
            else if (iequals(val1, "filter")) RuntimeState::settings.antialias = 1;
            else if (iequals(val1, "adaptive1")) RuntimeState::settings.antialias = 2;
            else if (iequals(val1, "adaptive2")) RuntimeState::settings.antialias = 3;
            else tools_error(line_count, key.c_str());
        }
        else if (iequals(key, "maxsamples") || iequals(key, "max_samples")) {
            RuntimeState::settings.maxsamples = static_cast<int>(ini.GetLongValue("", key.c_str(), 0));
            if (RuntimeState::settings.maxsamples < 1) tools_error(line_count, key.c_str());
        }
        else if (iequals(key, "maxscreenbuffer")) {
            long pages = ini.GetLongValue("", key.c_str(), 0);
            RuntimeState::settings.MaxBufferRAM = 1024L * pages;
            if (RuntimeState::settings.MaxBufferRAM < 1) tools_error(line_count, key.c_str());
        }
        else if (iequals(key, "aliasthreshold") || iequals(key, "alias_threshold")) {
            double threshold = ini.GetDoubleValue("", key.c_str(), 0.0);
            RuntimeState::settings.antialias_threshold = threshold * threshold;
            if (RuntimeState::settings.antialias_threshold < 0.0) tools_error(line_count, key.c_str());
        }
        else if (iequals(key, "pixelsize") || iequals(key, "pixel_size")) {
            int p_size = static_cast<int>(ini.GetLongValue("", key.c_str(), 0));
            if (p_size != 8 && p_size != 16 && p_size != 24 && p_size != 32) {
                swarning("Pixel size must be 8, 16, 24, or 32 bits\n");
                tools_error(line_count, key.c_str());
            }
            else {
                RuntimeState::settings.pixelsize = p_size;
            }
        }
        else if (iequals(key, "pixelencoding") || iequals(key, "pixel_encoding")) {
            if (iequals(val1, "none")) RuntimeState::settings.pixel_encoding = 0;
            else if (iequals(val1, "rle")) RuntimeState::settings.pixel_encoding = 1;
            else {
                // Handle raw fallback fallback numbers if applicable, or process as string
                RuntimeState::settings.pixel_encoding = static_cast<int>(ini.GetLongValue("", key.c_str(), 0));
            }
        }
        else if (iequals(key, "clustersize") || iequals(key, "cluster_size")) {
            RuntimeState::settings.clustersize = static_cast<int>(ini.GetLongValue("", key.c_str(), 0));
        }
        else if (iequals(key, "colinear")) {
            RuntimeState::settings.check_colineartriangles = iequals(val1, "off") ? 0 : 1;
        }
        else if (iequals(key, "status") || iequals(key, "line_counter")) {
            RuntimeState::status_flag = 1;
            if (iequals(val1, "none") || iequals(val1, "off")) {
                RuntimeState::status_flag = 0;
                RuntimeState::settings.tickflag = 0;
            }
            else if (iequals(val1, "totals")) RuntimeState::settings.tickflag = 1;
            else if (iequals(val1, "line"))   RuntimeState::settings.tickflag = 2;
            else if (iequals(val1, "pixel"))  RuntimeState::settings.tickflag = 3;
            else tools_error(line_count, key.c_str());
        }
        else if (iequals(key, "aborttest") || iequals(key, "abort_test")) {
            if (iequals(val1, "off") || iequals(val1, "false")) RuntimeState::Check_Abort_Flag = 0;
            else if (iequals(val1, "slow"))                     RuntimeState::Check_Abort_Flag = 2;
            else if (iequals(val1, "on") || iequals(val1, "true"))   RuntimeState::Check_Abort_Flag = 1;
            else tools_error(line_count, key.c_str());
        }
        else if (iequals(key, "warnings")) {
            if (iequals(val1, "on"))       RuntimeState::warnings_flag = 1;
            else if (iequals(val1, "off")) RuntimeState::warnings_flag = 0;
            else tools_error(line_count, key.c_str());
        }
        else if (iequals(key, "errors")) {
            if (iequals(val1, "on"))       RuntimeState::errors_flag = 1;
            else if (iequals(val1, "off")) RuntimeState::errors_flag = 0;
            else tools_error(line_count, key.c_str());
        }
        else if (iequals(key, "dither")) {
            if (iequals(val1, "on"))       Global::Dither_Flag = 1;
            else if (iequals(val1, "off")) Global::Dither_Flag = 0;
            else tools_error(line_count, key.c_str());            
        }
        else if (iequals(key, "shadeflags") || iequals(key, "shade_flags")) {
            if (iequals(val1, "default")) {
                if (RuntimeState::settings.Render_Method == rmode::RAY_TRACING) {
                    RuntimeState::scene.Global_Shade_Flag = SHADOW_CHECK | REFLECT_CHECK |
                        TRANSMIT_CHECK | UV_CHECK | NORMAL_CORRECT;
                }
                else {
                    RuntimeState::scene.Global_Shade_Flag = 0;
                }
            }
            else {
                RuntimeState::scene.Global_Shade_Flag = static_cast<int>(ini.GetLongValue("", key.c_str(), 0));
            }
            if (RuntimeState::scene.Global_Shade_Flag > ALL_SHADE_FLAGS) tools_error(line_count, key.c_str());
        }
        else if (iequals(key, "shadow_tolerance")) {
            RuntimeState::rayeps = ini.GetDoubleValue("", key.c_str(), 0.0);
            if (RuntimeState::rayeps < 0.0) tools_error(line_count, key.c_str());
        }
        else if (iequals(key, "csg_tolerance")) {
            RuntimeState::settings.csg_leg_tolerance = ini.GetDoubleValue("", key.c_str(), 0.0);
            if (RuntimeState::settings.csg_leg_tolerance < 0.0) tools_error(line_count, key.c_str());
        }
        else if (iequals(key, "csg_subdivisions")) {
            RuntimeState::settings.csg_subdivision_depth = static_cast<int>(ini.GetLongValue("", key.c_str(), 0));
            if (RuntimeState::settings.csg_subdivision_depth < 0) tools_error(line_count, key.c_str());
        }
        else if (iequals(key, "optimizer")) {
            if (iequals(val1, "none")) RuntimeState::settings.Optimizer = 0;
            else if (iequals(val1, "slabs") || iequals(val1, "bounding_slabs")) RuntimeState::settings.Optimizer = 1;
            else {
                swarning("Optimization method must be: none or slabs\n");
                tools_error(line_count, key.c_str());
            }
        }
        // -----------------------------------------------------------------
        // 3. MULTI-VALUE KEYS (Resolution / Image Windows)
        // -----------------------------------------------------------------
        else if (iequals(key, "resolution")) {
            // SimpleIni parses multiple space-separated strings as one single value string.
            // We can break it up cleanly via sscanf on the sub-value string.
            int res_x = 0, res_y = 0;
            if (sscanf(raw_val, "%d %d", &res_x, &res_y) == 2) {
                RuntimeState::scene.Eye.view_xres = res_x;
                RuntimeState::scene.Eye.view_yres = res_y;
            }
        }
        else if (iequals(key, "screen_window")) {
            int x0, y0, xl, yl;
            if (sscanf(raw_val, "%d %d %d %d", &x0, &y0, &xl, &yl) == 4) {
                Global::Display_x0 = x0;
                Global::Display_y0 = y0;
                Global::Display_xl = xl;
                Global::Display_yl = yl;
            }
        }
        else if (iequals(key, "image_window")) {
            int x0, y0, xl, yl;
            if (sscanf(raw_val, "%d %d %d %d", &x0, &y0, &xl, &yl) == 4) {
                RuntimeState::scene.Eye.view_x0 = x0;
                RuntimeState::scene.Eye.view_y0 = y0;
                RuntimeState::scene.Eye.view_xl = xl;
                RuntimeState::scene.Eye.view_yl = yl;
            }
        }
        else {
            swarning("Unknown key: %s in polyray.ini\n", key.c_str());
        }
    }
}
