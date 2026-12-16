#pragma once
#include "g3_miot.h"
#if defined(PHICOMM_G3_MIOT_RESEARCH)
#include "g3_miot_research.h"
namespace g3miot { inline Profile productProfile(){return researchProfile();} }
#define PHICOMM_G3_MIOT_PROFILE_PRESENT 1
#endif
// Generated only from the user's authorized product definition; excluded from
// Git. Public builds intentionally have no assigned instance IDs.
#if !defined(PHICOMM_G3_MIOT_RESEARCH) && defined(__has_include)
#if __has_include("g3_miot_product.local.h")
#include "g3_miot_product.local.h"
#define PHICOMM_G3_MIOT_PROFILE_PRESENT 1
#endif
#endif
#ifndef PHICOMM_G3_MIOT_PROFILE_PRESENT
namespace g3miot { inline Profile productProfile(){return {nullptr,0};} }
#endif
