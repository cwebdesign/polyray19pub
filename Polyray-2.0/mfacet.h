#pragma once
#if !defined(__MFACET_DEFS)
#define __MFACET_DEFS

#include "defs3.h"
// Microfacet functions 
float D_Phong_Init(Flt);
float D_Blinn_Init(Flt);
float D_Gaussian_Init(Flt);
float D_Reitz_Init(Flt);
float D_Cook_Init(Flt);
float D_Phong(NuVec, NuVec, NuVec, Flt);
float D_Phong_Improved(NuVec, NuVec, NuVec, Flt);
float D_Blinn(NuVec, NuVec, NuVec, Flt);
float D_Gaussian(NuVec, NuVec, NuVec, Flt);
float D_Reitz(NuVec, NuVec, NuVec, Flt);
float D_Cook(NuVec, NuVec, NuVec, Flt);

#endif /* __MFACET_DEFS */

