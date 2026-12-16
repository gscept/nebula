#pragma once
//------------------------------------------------------------------------------
/**
    @file naxfileformatstructs.h
    
    NAX file format structures.
    
    @copyright
    (C) 2009 Radon Labs GmbH
    (C) 2013-2020 Individual contributors, see AUTHORS file
*/
#include "core/types.h"
#include "util/string.h"
#include "math/quat.h"

namespace Characters
{
#pragma pack(push, 1)

#define NEBULA_NSK3_MAGICNUMBER 'NS01'

//------------------------------------------------------------------------------
/** 
    NSK3 file format structs.

    NOTE: keep all header-structs 4-byte aligned!
*/

struct Nsk3Header
{
    uint magic;
    uint numSkeletons;
};

struct Nsk3Skeleton
{
    uint numJoints;
};

/// the longest joint name the format keeps; longer ones are cut
static const int Nsk3JointNameLength = 64;

struct NEBULA_ALIGN16 Nsk3Joint
{
    // NOTE: a plain char array, long enough that real joint names fit whole: the field used to be a
    // Util::String, whose object bytes (heap pointer, local buffer, sizes) were what got written,
    // so names were cut at 24 chars and long names that only differ past char 24
    // (Character1_LeftHandIndex1/2/3) collapsed to one name and collided in SkeletonLoader.
    // The joint record grows with the field (144 to 176 bytes), so .nsk files written by the old
    // writer need repackaging; the magic stays NS01
    char name[Nsk3JointNameLength];
    float bind[16];
    float rotation[4];
    float translation[3];
    float scale[3];
    int parent;
    int index;
};

#pragma pack(pop)
} // namespace Characters   
