//------------------------------------------------------------------------------
//  quaterniontest.cc
//  (C) 2009 Radon Labs GmbH
//------------------------------------------------------------------------------
#include "stdneb.h"

#include "quaterniontest.h"
#include "math/quat.h"
#include "math/vec3.h"
#include "mathtestutil.h"
#include "stackalignment.h"
#include "testbase/stackdebug.h"

using namespace Math;


namespace Test
{
__ImplementClass(Test::QuaternionTest, 'QTTS', Test::TestCase);

//------------------------------------------------------------------------------
/**
*/
void
QuaternionTest::Run()
{
    STACK_CHECKPOINT("Test::QuaternionTest::Run()");

    quat q0, q1, q2;

    // if numbers are the same, only all signeds are swapped, the quaternions represent the same rotation/orientation
    VERIFY(quaternionequal(quat(-0.525582f, -0.772620f, -0.133313f, -0.330225f),
        quat( 0.525582f,  0.772620f,  0.133313f,  0.330225f)));

    // inverse
    const quat qUnnormalized( 1.0f, 2.0f, -0.5, -2.0f);
    q0 = inverse(qUnnormalized);
    VERIFY(quaternionequal(q0, quat(-0.108108f, -0.216216f, 0.054054f, -0.216216f)));

    // normalize
    // conjugated of a unit-q must be the same as its inverse
    const quat qNormalized = normalize(qUnnormalized);
    VERIFY(scalarequal(1.0f, length(qNormalized)));
    VERIFY(scalarequal(1.0f, lengthsq(qNormalized)));
    q0 = conjugate(qNormalized);
    q1 = inverse(qNormalized);
    VERIFY(quaternionequal(q0, q1));

    // construction/assignment/comp�arison
    {
        quat a(1.0f, 2.0f, 3.0f, 4.0f);
        quat b(4.0f, 3.0f, 2.0f, 1.0f);
        quat aa(a);
        quat bb;
        bb = b;
        VERIFY(aa == a);
        VERIFY(bb == b);
        VERIFY(a != b);
        VERIFY(aa != bb);
        VERIFY(a == quat(1.0f, 2.0f, 3.0f, 4.0f));
    }

    // load and store aligned
    NEBULA_ALIGN16 const scalar fAlignedLoad[4] = { 1.0f, 2.0f, 3.0f, 4.0f };
    NEBULA_ALIGN16 scalar fAlignedStore[4];
    // check alignment
    n_assert(!((size_t)fAlignedLoad & 0xF));
    n_assert(!((size_t)fAlignedStore & 0xF));
    q0.load(fAlignedLoad);
    VERIFY(q0 == vec4(1.0f, 2.0f, 3.0f, 4.0f));
    // load unaligned must work with aligned data too
    q0.loadu(fAlignedLoad);
    VERIFY(q0 == vec4(1.0f, 2.0f, 3.0f, 4.0f));
    q0.store(fAlignedStore);
    VERIFY((fAlignedStore[0] == 1.0f) && (fAlignedStore[1] == 2.0f) && (fAlignedStore[2] == 3.0f) && (fAlignedStore[3] == 4.0f));
    // store unaligned must work with aligned data too
    q0.storeu(fAlignedStore);
    VERIFY((fAlignedStore[0] == 1.0f) && (fAlignedStore[1] == 2.0f) && (fAlignedStore[2] == 3.0f) && (fAlignedStore[3] == 4.0f));
    q0.stream(fAlignedStore);
    VERIFY((fAlignedStore[0] == 1.0f) && (fAlignedStore[1] == 2.0f) && (fAlignedStore[2] == 3.0f) && (fAlignedStore[3] == 4.0f));
    
    // load and store unaligned
    NEBULA_ALIGN16 const scalar fAlignedLoadBase[5] = { 0.0f, 1.0f, 2.0f, 3.0f, 4.0f };
    NEBULA_ALIGN16 scalar fAlignedStoreBase[5];
    const scalar *fUnalignedLoad = fAlignedLoadBase + 1;
    scalar *fUnalignedStore = fAlignedStoreBase + 1;
    // check un-alignment
    n_assert(((size_t)fUnalignedLoad & 0xF));
    n_assert(((size_t)fUnalignedStore & 0xF));
    q0.loadu(fUnalignedLoad);
    VERIFY(q0 == vec4(1.0f, 2.0f, 3.0f, 4.0f));
    q0.storeu(fUnalignedStore);
    VERIFY((fUnalignedStore[0] == 1.0f) && (fUnalignedStore[1] == 2.0f) && (fUnalignedStore[2] == 3.0f) && (fUnalignedStore[3] == 4.0f));

    // test 16-byte alignment of embedded members on the stack, if we use SSE/SSE2 on windows or
    // xbox or ps3
#if (__WIN32__ && !defined(_XM_NO_INTRINSICS_))
    {
        testStackAlignment16<quat>(this);
    }
#endif

	// set
	q0.set(-1.0f, 3.0f, 2.05f, -222.463f);
	VERIFY(quaternionequal(q0, quat(-1.0f, 3.0f, 2.05f, -222.463f)));
	VERIFY(-1.0f == q0.x);
	VERIFY(3.0f == q0.y);
	VERIFY(2.05f == q0.z);
	VERIFY(-222.463f == q0.w);
	q0.x = -99.0f;
	q0.y = -100.0f;
	q0.z = -101.0f;
	q0.w = -102.0f;
	VERIFY(-99.0f == q0.x);
	VERIFY(-100.0f == q0.y);
	VERIFY(-101.0f == q0.z);
	VERIFY(-102.0f == q0.w);
	q0.x = -199.0f;
	q0.y = -1100.0f;
	q0.z = -1101.0f;
	q0.w = -1102.0f;
	VERIFY(-199.0f == q0.x);
	VERIFY(-1100.0f == q0.y);
	VERIFY(-1101.0f == q0.z);
	VERIFY(-1102.0f == q0.w);

	// length lengthsq
	q0.set(0.0f, 0.0f, 0.0f, 1.0f);
	VERIFY(scalarequal(1.0f, length(q0)));
	VERIFY(scalarequal(1.0f, lengthsq(q0)));
	q0.set(2.0f, 3.0f, 4.0f, 5.0f);
	VERIFY(scalarequal(7.348469f, length(q0)));
	VERIFY(scalarequal(54.0f, lengthsq(q0)));
	// conjugate
	q1 = conjugate(q0);
	VERIFY(quaternionequal(q1, quat(-2.0f,-3.0f,-4.0f,5.0f)));

	// dot
	q0 = normalize(quat(2.0f, 3.0f, 4.0f, 5.0f));
	q1 = normalize(quat(-1.0f, -223.0f, 0.0f, 9.0f));
	VERIFY(scalarequal(-0.381694f, dot(q0, q1)));

	// identity
	q0 = quat();
	VERIFY(q0 == quat(0.0f, 0.0f, 0.0f, 1.0f));

	// multiply. The right operand is the one applied first, which is the same order as mat4 multiplies
	q0 = normalize(quat(2.0f, 3.0f, 4.0f, 5.0f));
	q1 = normalize(quat(-1.0f, -223.0f, 0.0f, 9.0f));
	q2 = q0 * q1;
	VERIFY(quaternionequal(q2, quat(0.551809f, -0.665830f, -0.248162f, 0.436570f)));

	// The product has to be the same rotation as the product of the matrices the two quaternions build, and it
	// has to turn a vector by the right operand first and the left one after it
	{
		const mat4 mProd = rotationquat(q0) * rotationquat(q1);
		const mat4 qProd = rotationquat(q2);
		VERIFY(nearequal(mProd.row0(), qProd.row0(), TEST_EPSILON));
		VERIFY(nearequal(mProd.row1(), qProd.row1(), TEST_EPSILON));
		VERIFY(nearequal(mProd.row2(), qProd.row2(), TEST_EPSILON));
		VERIFY(nearequal(mProd.row3(), qProd.row3(), TEST_EPSILON));

		const vec3 turned(1.0f, 0.0f, 0.0f);
		VERIFY(nearequal(rotate(q2, turned), rotate(q0, rotate(q1, turned)), TEST_EPSILON));
	}

	// rotationaxis
	const vec3 rotaxis = normalize(vec3(1.0f, 3.0f, 5.0f));
	q0 = rotationquataxis(rotaxis, -1.348f);
	VERIFY(quaternionequal(q0, quat(-0.105495f, -0.316485f, -0.527475f, 0.781331f)));

	// rotationmatrix
	mat4 rot = rotationy(-2.0f) * rotationx(1.0f);
	q0 = rotationmatrix(rot);
	VERIFY(quaternionequal(q0, quat(-0.259035f, 0.738460f, -0.403423f, -0.474160f)));

	q0 = rotationmatrix(rot);
	VERIFY(quaternionequal(q0, quat(-0.259035f, 0.738460f, -0.403423f, -0.474160f)));

	// rotationpitchyawroll
	q0 = quatpitchyawroll(3.0f, -7.0f, -2.0f);
	VERIFY(quaternionequal(q0, quat(-0.483822435, 0.799433947, -0.133313209, -0.330225378)));

	// 2 quaternions with the same numbers, but swapped signs represent the same rotation/orientation,
	// thus the result-matrix must be the same
	const mat4 ma = rotationquat(quat( 0.525582f, -0.772620f,  0.133313f,  0.330225f));
	const mat4 mb = rotationquat(quat(-0.525582f,  0.772620f, -0.133313f, -0.330225f));
	VERIFY(mat4equal(ma, mb));

	// slerp
	q0 = normalize(quat(1.0f, 2.0f, 3.0f, 4.0f));
	q1 = normalize(quat(4.0f, 3.0f, 2.0f, 1.0f));
	q2 = slerp(q0, q1, 0.0f);
	VERIFY(quaternionequal(q0, q2));
	q2 = slerp(q0, q1, 1.0f);
	VERIFY(quaternionequal(q1, q2));
	q2 = slerp(q0, q1, -0.15f);
	VERIFY(quaternionequal(q2, quat(0.078387f, 0.310878f, 0.543369f, 0.775861f)));
	q2 = slerp(q0, q1, 0.15f);
	VERIFY(quaternionequal(q2, quat(0.283860f, 0.413614f, 0.543369f, 0.673124f)));
	q2 = slerp(q0, q1, 0.5f);
	VERIFY(quaternionequal(q2, quat(0.500000f, 0.500000f, 0.500000f, 0.500000f)));
	q2 = slerp(q0, q1, 0.789f);
	VERIFY(quaternionequal(q2, quat(0.646757f, 0.539120f, 0.431484f, 0.323847f)));
	q2 = slerp(q0, q1, 1.1f);
	VERIFY(quaternionequal(q2, quat(0.762011f, 0.545786f, 0.329562f, 0.113337f)));

	// to_axisangle
	q0 = normalize(quat(1.0f, 2.0f, 3.0f, 4.0f));
	vec4 outAxis;
	scalar outAngle;
	to_axisangle(q0, outAxis, outAngle);
	VERIFY(vec4equal(outAxis, vec4(0.182574f, 0.365148f, 0.547723f, 0.0f)));
	VERIFY(scalarequal(outAngle, 1.504080f));

	// exp
	q0 = normalize(quat(1.0f, 2.0f, 3.0f, 4.0f));
	q0 = quatExp(q0);
	VERIFY(quaternionequal(q0, quat(0.168702f, 0.337403f, 0.506105f, 0.775601f)));

	// ln
	q0 = normalize(quat(1.0f, 2.0f, 3.0f, 4.0f));
	q0 = ln(q0);
	VERIFY(quaternionequal(q0, quat(0.200991f, 0.401982f, 0.602974f, 0.0f)));

	// w can round to just above 1
	q0 = quat(0.0f, 0.0f, 0.0f, 1.0000001f);
	to_axisangle(q0, outAxis, outAngle);
	VERIFY(scalarequal(outAngle, 0.0f));
	VERIFY(quaternionequal(ln(q0), quat(0.0f, 0.0f, 0.0f, 0.0f)));

	// todo barycentric
}

}
