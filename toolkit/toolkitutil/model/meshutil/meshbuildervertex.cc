//------------------------------------------------------------------------------
//  meshbuildervertex.cc
//  (C) 2009 Radon Labs GmbH
//  (C) 2013-2016 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "foundation/stdneb.h"
#include "meshbuildervertex.h"

namespace ToolkitUtil
{
using namespace Math;

//------------------------------------------------------------------------------
/**
*/
MeshBuilderVertex::MeshBuilderVertex() :
    componentMask(Position)
    , flagMask(0)
{
    this->attributes.skin.indices = { 0, 0, 0, 0 };
}

//------------------------------------------------------------------------------
/**
    Lexicographic comparison of n values, returns -1, 0 or +1
*/
template <typename T>
static int
CompareValues(const T* lhs, const T* rhs, SizeT n)
{
    for (IndexT i = 0; i < n; i++)
    {
        if (lhs[i] < rhs[i])
        {
            return -1;
        }
        if (lhs[i] > rhs[i])
        {
            return 1;
        }
    }
    return 0;
}

//------------------------------------------------------------------------------
/**
    Returns +1 if this vertex is greater then other vertex, -1 if 
    this vertex is less then other vertex, 0 if vertices
    are equal. The order is lexicographic over the components in the
    mask, so it is a strict weak ordering and equal vertices sort next
    to each other.
*/
int
MeshBuilderVertex::Compare(const MeshBuilderVertex& rhs) const
{
    n_assert(this->componentMask == rhs.componentMask);

    int res = CompareValues(&this->base.position.x, &rhs.base.position.x, 3);
    if (res != 0)
    {
        return res;
    }
    res = CompareValues(&this->base.uv.x, &rhs.base.uv.x, 2);
    if (res != 0)
    {
        return res;
    }
    if (AllBits(this->componentMask, Components::Normals))
    {
        res = CompareValues(&this->attributes.normal.normal.x, &rhs.attributes.normal.normal.x, 3);
        if (res != 0)
        {
            return res;
        }
        res = CompareValues(&this->attributes.normal.tangent.x, &rhs.attributes.normal.tangent.x, 3);
        if (res != 0)
        {
            return res;
        }
        res = CompareValues(&this->attributes.normal.sign, &rhs.attributes.normal.sign, 1);
        if (res != 0)
        {
            return res;
        }
    }
    if (AllBits(this->componentMask, Components::Color))
    {
        res = CompareValues(&this->attributes.color.color.x, &rhs.attributes.color.color.x, 4);
        if (res != 0)
        {
            return res;
        }
    }
    if (AllBits(this->componentMask, Components::SecondUv))
    {
        res = CompareValues(&this->attributes.secondUv.uv2.x, &rhs.attributes.secondUv.uv2.x, 2);
        if (res != 0)
        {
            return res;
        }
    }
    if (AllBits(this->componentMask, Components::SkinIndices | Components::SkinWeights))
    {
        res = CompareValues(&this->attributes.skin.weights.x, &rhs.attributes.skin.weights.x, 4);
        if (res != 0)
        {
            return res;
        }
        res = CompareValues(this->attributes.skin.indices.v, rhs.attributes.skin.indices.v, 4);
        if (res != 0)
        {
            return res;
        }
    }
    return 0;
}

//------------------------------------------------------------------------------
/**
*/
bool
MeshBuilderVertex::operator==(const MeshBuilderVertex& rhs) const
{
    return (0 == this->Compare(rhs));
}

//------------------------------------------------------------------------------
/**
*/
bool
MeshBuilderVertex::operator!=(const MeshBuilderVertex& rhs) const
{
    return (0 != this->Compare(rhs));
}

//------------------------------------------------------------------------------
/**
*/
bool
MeshBuilderVertex::operator<(const MeshBuilderVertex& rhs) const
{
    return (-1 == this->Compare(rhs));
}

//------------------------------------------------------------------------------
/**
*/
bool
MeshBuilderVertex::operator>(const MeshBuilderVertex& rhs) const
{
    return (+1 == this->Compare(rhs));
}

//------------------------------------------------------------------------------
/**
*/
void
MeshBuilderVertex::Transform(const mat4& m)
{
    this->base.position = m * this->base.position;

    if (AllBits(this->componentMask, Components::Normals))
    {
        this->attributes.normal.normal = m * Math::vector(this->attributes.normal.normal);
        this->attributes.normal.normal = normalize(this->attributes.normal.normal);
        this->attributes.normal.tangent = m * Math::vector(this->attributes.normal.tangent);
        this->attributes.normal.tangent = normalize(this->attributes.normal.tangent);
    }
}

} // namespace ToolkitUtil