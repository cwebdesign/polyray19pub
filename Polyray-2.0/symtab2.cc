/**
 * @file symtab2.cc
 * @brief Name table for scene-language identifiers.
 *
 * Insert, lookup, and release of named definitions.
 * Object copy, delete, and the scene bin tree are in symtab.cc.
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

#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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

/* Use this define to print each function name as it is entered */
/* #define DEBUG_FN_CALLS */

// Main symbol table data structure
typedef struct token_struct_v2 *tokenv2ptr;
/** @brief One symbol-table entry (definition of a named scene-language identifier). */
struct token_struct_v2 {
   std::string sname; /**< Stored symbol name. */
   int      type;     /**< ShapeType value stored as an int. */
   int      sflag;    /**< Non-zero when this is a static (persistent across frames) definition. */
   void    *data;     /**< Owned payload. Freed by Delete_Definition_v2(). */
};

static std::map<std::string, std::vector<token_struct_v2*>> symbols;


/** @brief Reset a Viewpoint to safe default values.
 *
 *  Sets a 256x256 resolution, places the camera at (0,0,-1) looking at the
 *  origin, 22.5 deg half-angle, and clears all buffer pointers.
 *  @param eye  Viewpoint to initialise in place.
 */
static void
Initialize_Eye(Viewpoint *eye)
{
   /* Uninitialize the focal distance */
   eye->view_x0 = -1;
   eye->view_y0 = -1;
   eye->view_xl = -1;
   eye->view_yl = -1;
   eye->view_xres = 256;
   eye->view_yres = 256;
   MakeVector(0, 0, -1, eye->view_from);
   MakeVector(0, 0,  0, eye->view_at);
   MakeVector(0, 1,  0, eye->view_up);
   eye->view_angle = degtorad(22.5);
   eye->view_hither = py::SMALL;
   eye->view_yon = py::PLY_HUGE;
   eye->view_aperture = 0.0;
   eye->view_aspect = 1.0;
   eye->view_focaldist = -1.0;
   eye->WS = nullptr;
   eye->ZBuffer = nullptr;
   eye->SBuffer = nullptr;
}


/** @brief Allocate a default-constructed token_struct_v2.
 *  @return The new entry. Allocation failure throws std::bad_alloc.
 */
static token_struct_v2* FactoryTokenStruc_v2(void)
{
    auto new_p = new token_struct_v2();//works
    //auto new_node = std::make_unique<struct exper_node_struct>();
    Ensures(new_p != nullptr);
    return new_p;
}


/** @brief Free all expression-node fields of a Special_Surface and then delete it.
 *
 *  Each NODE_PTR field is released via deallocate_node(); the struct itself
 *  is freed with @c delete.
 *  @param surf  Special_Surface to destroy. A null pointer is ignored.
 */
static void deallocate_surface(Special_Surface* surf)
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



/** @brief Free the payload of a symbol-table entry.
 *
 *  The entry object itself is not deleted. An unrecognised type calls serror().
 *  @param entry Symbol-table entry whose data payload is freed.
 */
static void Delete_Definition_v2(token_struct_v2& entry)
{
   switch (ShapeType(entry.type)) {
   case ShapeType::Particle:
      DeleteParticle((Particle *)entry.data);
      break;
   case ShapeType::Expression:
      deallocate_node((NODE_PTR)entry.data);
      break;
   case ShapeType::Transform:
      delete static_cast<Transform*>(entry.data);
      break;
   case ShapeType::Surface:
      deallocate_surface((Special_Surface*)entry.data);
      break;
   case ShapeType::String:
      polyray_free(entry.data);
      break;
   case ShapeType::Texture:
      TextureDelete((Texture*)entry.data);
      break;
   case ShapeType::Texture_Map:
      delete_texture_map((texture_map_entries)entry.data);
      break;
   case ShapeType::Object:
      Delete_Object((Object*)entry.data);
      break;
   default:
      serror("Bad type value in 'Delete_Definition_v2'\n");
   }
}




/** @brief Append a definition for @p token, creating the name if needed.
 *  @param token Symbol name.
 *  @param value Definition pointer to store at the end of the name's stack.
 */
static void Install_Token(std::string_view token, tokenv2ptr value)
{
   symbols[std::string(token)].push_back(value);
}

/** @brief Look up a symbol by name in the symbol table.
 *  @param token Symbol name to search for.
 *  @return The newest definition, or nullptr if the name is missing
 *          or its stack is empty.
 */
static tokenv2ptr Lookup_Token(std::string_view token)
{
   auto node = symbols.find(std::string(token));
   if (node == symbols.end() || node->second.empty())
      return nullptr;
   return node->second.back();
}

/** @brief Push a new definition for @p token onto the symbol-table overload stack.
 *
 *  Appends @p data so Lookup_Token() returns it as the newest definition.
 *  @param token  Symbol name.
 *  @param data   New tokenv2ptr to push as the active definition.
 */
static void Push_Token(std::string token, tokenv2ptr data)
{
   Install_Token(token, data);
}

/**
 * @brief Insert a definition, or replace the current one when it is static.
 *
 * A missing name or a non-static definition is pushed as the newest entry.
 * A static definition frees the current payload and reuses that entry.
 * @param name Token name.
 * @param def_type Data type tag.
 * @param data Data payload. An expression may be folded unless @p noeval_flag is set.
 * @param static_flag Non-zero when the definition is static.
 * @param noeval_flag Non-zero to skip expression folding.
 */
void Insert_Definition(const char *name, int def_type, void *data,
                  int static_flag, int noeval_flag)
{
   int found, i;
   Flt fval;
   Vec vval;
   NODE_PTR nval;
   tokenv2ptr entries;

   entries = Lookup_Token(name);
   found = (entries == nullptr ? 0 : 1);

   /* If it wasn't there then add it. If it was there but wasn't a static
      variable, then overload it. */
   if (!found || !static_flag) {
      entries = FactoryTokenStruc_v2();
      if (entries == nullptr)
         serror("Failed to allocate space for symbol: '%s'\n", name);
      //entries->name = new char[name.length() + 1];
      entries->sname = name; // new char[strlen(name) + 1];               
      }
   else
      /* If it was there & was static, then remove the old definition */
      Delete_Definition_v2(*entries);

   /* Build the new symbol entry */
   entries->type = def_type;
   entries->sflag = static_flag;

   // For expressions, we try to reduce the data to a float or vector 
   if (!noeval_flag && def_type == std::to_underlying(ShapeType::Expression)) {
      i = eval_node(nullptr, (NODE_PTR)data, &fval, vval, &nval);
      if (i == 1) {
         entries->data = make_value_node(fval);
         deallocate_node((NODE_PTR)data);
         }
      else if (i == 2) {
         entries->data = make_vec_node(vval[0], vval[1], vval[2]);
         deallocate_node((NODE_PTR)data);
         }
      else
         entries->data = data;
      }
   else
      entries->data = data;

   /* If this is a new entry, then push it onto the symbol table */
   if (!found || !static_flag)
      Push_Token(entries->sname, entries);
}

/**
 * @brief Look up the newest definition of a name.
 * @param name Token name.
 * @param def_type Receives the type tag, or Null when the name is missing.
 * @param data Receives the payload, or nullptr when the name is missing.
 */
void Lookup_Definition(std::string_view name, int *def_type, void **data)
{
   #ifdef DEBUG_FN_CALLS
   smessage("symtab::Lookup_Definition");
   #endif
   tokenv2ptr entries = Lookup_Token(name);
   if (entries == nullptr) {
      *def_type = std::to_underlying(ShapeType::Null);
      *data = nullptr;
      }
   else {
      *def_type = entries->type;
      *data = entries->data;
      }

   #ifdef DEBUG_FN_CALLS
   smessage("symtab::Lookup_Definition returning");
   #endif
}

/**
 * @brief Return the stored name of a symbol.
 * @param name Token to query.
 * @return The stored name, or "" if the symbol is not found.
 */
std::string Lookup_String(std::string_view name)
{
    tokenv2ptr entries = Lookup_Token(name);
   if (entries == nullptr)
      return "";
   else
      return entries->sname;
}



/** @brief Clear the symbol table, retaining static definitions
 *  when @p all_flag is 0.
 *  @param all_flag  Non-zero to delete everything; 0 to preserve static entries.
 */
static void Delete_All_Definitions(int all_flag)
{
    for (auto symbol_it = symbols.begin(); symbol_it != symbols.end();) {
        auto& definitions = symbol_it->second;

        for (auto definition_it = definitions.end();
            definition_it != definitions.begin();) {
            --definition_it;
            tokenv2ptr definition = *definition_it;

            if (all_flag || definition->sflag == 0) {
                Delete_Definition_v2(*definition);
                delete definition;
                definition_it = definitions.erase(definition_it);
            }
        }

        if (definitions.empty())
            symbol_it = symbols.erase(symbol_it);
        else
            ++symbol_it;
    }
}

/**
 * @brief Reset scene state for a new frame.
 *
 * Clears the scene bin tree, background, viewpoint, haze, and draw list.
 * Named definitions are left in place.
 */
void Initialize_Symtab(void)
{
   /* Reset the root storage for all objects */
   Initialize_BinTree(RuntimeState::scene.Root);

   /* Lets make sure the background color is properly reset every frame */
   MakeVector(0, 0, 0, RuntimeState::BackgroundColor);
   RuntimeState::Background = nullptr;

   /* Set default values for the viewpoint */
   Initialize_Eye(&RuntimeState::scene.Eye);

   /* Uninitialize haze */
   RuntimeState::Global_Haze = 0.0;

   Draw_Commands = nullptr;
}

/**
 * @brief Release the scene tree, named definitions, background, and draw list.
 * @param all_flag Non-zero to remove static definitions as well.
 */
void Deallocate_Symtab(int all_flag)
{
   Delete_BinTree(&RuntimeState::scene.Root);
   Delete_All_Definitions(all_flag);

   if (RuntimeState::Background != nullptr) {
      deallocate_node(RuntimeState::Background);
      RuntimeState::Background = nullptr;
      }

   delete_draw_nodes(Draw_Commands);
   Draw_Commands = nullptr;
}
