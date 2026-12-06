#include "Matrix4x4.h"

#include "Library/Math/Simd.h"


bool FMatrix4x4::TryInverse( FMatrix4x4& OutInverse ) const
{
	const float32 s0 = m[0][0] * m[1][1] - m[1][0] * m[0][1];
	const float32 s1 = m[0][0] * m[1][2] - m[1][0] * m[0][2];
	const float32 s2 = m[0][0] * m[1][3] - m[1][0] * m[0][3];
	const float32 s3 = m[0][1] * m[1][2] - m[1][1] * m[0][2];
	const float32 s4 = m[0][1] * m[1][3] - m[1][1] * m[0][3];
	const float32 s5 = m[0][2] * m[1][3] - m[1][2] * m[0][3];
	const float32 c5 = m[2][2] * m[3][3] - m[3][2] * m[2][3];
	const float32 c4 = m[2][1] * m[3][3] - m[3][1] * m[2][3];
	const float32 c3 = m[2][1] * m[3][2] - m[3][1] * m[2][2];
	const float32 c2 = m[2][0] * m[3][3] - m[3][0] * m[2][3];
	const float32 c1 = m[2][0] * m[3][2] - m[3][0] * m[2][2];
	const float32 c0 = m[2][0] * m[3][1] - m[3][0] * m[2][1];

	const float32 Det = s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0;
	// 特異かどうかは、行列式の大きさを、行列そのものの大きさと比べて決める。行列式は、成分の大きさの積で小さくなる（0.001 倍に縮めた変換は 1e-9、幅 1280・高さ 720・奥行き 1000 の正射影は 4e-9）ので、
	// 絶対値の基準（以前は 1e-8）では、逆行列のある行列が「特異」にされていた。各行の最大の成分の積（行列式の上限の目安）に対する割合が、float の丸めの大きさ（1e-7）以下のときだけ、特異とする。
	// 最後の列が (0, 0, 0, 1) のアフィン変換は、行列式が 3 x 3 の部分の行列式と同じなので、平行移動の行（大きな値になりうる）を比べに入れない。NaN は、特異として断る。
	const bool bAffine = m[0][3] == 0.0f && m[1][3] == 0.0f && m[2][3] == 0.0f && m[3][3] == 1.0f;
	float64 RowScale = 1.0;
	for ( int32 Row = 0; Row < ( bAffine ? 3 : 4 ); ++Row )
	{
		float64 RowMax = 0.0;
		for ( int32 Column = 0; Column < ( bAffine ? 3 : 4 ); ++Column )
		{
			const float64 Value = NMath::Abs( static_cast<float64>( m[Row][Column] ) );
			RowMax = Value > RowMax ? Value : RowMax;
		}
		RowScale *= RowMax;
	}
	if ( !( static_cast<float64>( NMath::Abs( Det ) ) > 1.0e-7 * RowScale ) )
	{
		return false;
	}

	const float32 InvDet = 1.0f / Det;
	FMatrix4x4 R;
	R.m[0][0] = (  m[1][1] * c5 - m[1][2] * c4 + m[1][3] * c3 ) * InvDet;
	R.m[0][1] = ( -m[0][1] * c5 + m[0][2] * c4 - m[0][3] * c3 ) * InvDet;
	R.m[0][2] = (  m[3][1] * s5 - m[3][2] * s4 + m[3][3] * s3 ) * InvDet;
	R.m[0][3] = ( -m[2][1] * s5 + m[2][2] * s4 - m[2][3] * s3 ) * InvDet;

	R.m[1][0] = ( -m[1][0] * c5 + m[1][2] * c2 - m[1][3] * c1 ) * InvDet;
	R.m[1][1] = (  m[0][0] * c5 - m[0][2] * c2 + m[0][3] * c1 ) * InvDet;
	R.m[1][2] = ( -m[3][0] * s5 + m[3][2] * s2 - m[3][3] * s1 ) * InvDet;
	R.m[1][3] = (  m[2][0] * s5 - m[2][2] * s2 + m[2][3] * s1 ) * InvDet;

	R.m[2][0] = (  m[1][0] * c4 - m[1][1] * c2 + m[1][3] * c0 ) * InvDet;
	R.m[2][1] = ( -m[0][0] * c4 + m[0][1] * c2 - m[0][3] * c0 ) * InvDet;
	R.m[2][2] = (  m[3][0] * s4 - m[3][1] * s2 + m[3][3] * s0 ) * InvDet;
	R.m[2][3] = ( -m[2][0] * s4 + m[2][1] * s2 - m[2][3] * s0 ) * InvDet;

	R.m[3][0] = ( -m[1][0] * c3 + m[1][1] * c1 - m[1][2] * c0 ) * InvDet;
	R.m[3][1] = (  m[0][0] * c3 - m[0][1] * c1 + m[0][2] * c0 ) * InvDet;
	R.m[3][2] = ( -m[3][0] * s3 + m[3][1] * s1 - m[3][2] * s0 ) * InvDet;
	R.m[3][3] = (  m[2][0] * s3 - m[2][1] * s1 + m[2][2] * s0 ) * InvDet;

	OutInverse = R;
	return true;
}

//=============================================================================
// SIMD（NSimd）。スカラーの式と同じ順序で足すので、結果はビット列まで同じ
//=============================================================================
namespace
{
	// V.x * 行 0 + V.y * 行 1 + V.z * 行 2 + V.w * 行 3 を、( ( 先頭 + 2 番目 ) + 3 番目 ) + 4 番目 の順に足す（スカラーの Transform と同じ）
	FORCEINLINE NSimd::FFloat4 TransformRows( const NSimd::FFloat4 ( &Rows )[4], NSimd::FFloat4 X, NSimd::FFloat4 Y, NSimd::FFloat4 Z, NSimd::FFloat4 W )
	{
		NSimd::FFloat4 Sum = NSimd::Mul( X, Rows[0] );
		Sum = NSimd::Add( Sum, NSimd::Mul( Y, Rows[1] ) );
		Sum = NSimd::Add( Sum, NSimd::Mul( Z, Rows[2] ) );
		return NSimd::Add( Sum, NSimd::Mul( W, Rows[3] ) );
	}

	FORCEINLINE void LoadRows( const FMatrix4x4& Matrix, NSimd::FFloat4 ( &Rows )[4] )
	{
		for ( int32 Row = 0; Row < 4; ++Row )
		{
			Rows[Row] = NSimd::Load( Matrix.m[Row] );
		}
	}
}

FMatrix4x4 FMatrix4x4::operator*( const FMatrix4x4& B ) const
{
	NSimd::FFloat4 Rows[4];
	LoadRows( B, Rows );
	FMatrix4x4 Result;
	for ( int32 Row = 0; Row < 4; ++Row )
	{
		// 結果の行 = m[Row][0] * B の行 0 + m[Row][1] * B の行 1 + ...（成分ごとに、スカラーの式と同じ順序）
		const NSimd::FFloat4 Product = TransformRows( Rows, NSimd::Splat( m[Row][0] ), NSimd::Splat( m[Row][1] ), NSimd::Splat( m[Row][2] ), NSimd::Splat( m[Row][3] ) );
		NSimd::Store( Result.m[Row], Product );
	}
	return Result;
}

void FMatrix4x4::TransformVector4s( const FVector4* Vectors, FVector4* OutVectors, int32 Count ) const
{
	NSimd::FFloat4 Rows[4];
	LoadRows( *this, Rows );
	for ( int32 Index = 0; Index < Count; ++Index )
	{
		const FVector4 V = Vectors[Index]; // 出力が同じ配列でも壊れないよう、先に読む
		const NSimd::FFloat4 Product = TransformRows( Rows, NSimd::Splat( V.x ), NSimd::Splat( V.y ), NSimd::Splat( V.z ), NSimd::Splat( V.w ) );
		float32 Values[4];
		NSimd::Store( Values, Product );
		OutVectors[Index] = FVector4( Values[0], Values[1], Values[2], Values[3] );
	}
}

void FMatrix4x4::TransformVectors( const FVector3* Vectors, FVector3* OutVectors, int32 Count ) const
{
	NSimd::FFloat4 Rows[4];
	LoadRows( *this, Rows );
	const NSimd::FFloat4 Zero = NSimd::Zero();
	for ( int32 Index = 0; Index < Count; ++Index )
	{
		const FVector3 V = Vectors[Index];
		const NSimd::FFloat4 Product = TransformRows( Rows, NSimd::Splat( V.x ), NSimd::Splat( V.y ), NSimd::Splat( V.z ), Zero );
		float32 Values[4];
		NSimd::Store( Values, Product );
		OutVectors[Index] = FVector3( Values[0], Values[1], Values[2] );
	}
}

void FMatrix4x4::TransformPoints( const FVector3* Points, FVector3* OutPoints, int32 Count ) const
{
	NSimd::FFloat4 Rows[4];
	LoadRows( *this, Rows );
	const NSimd::FFloat4 One = NSimd::Splat( 1.0f );
	for ( int32 Index = 0; Index < Count; ++Index )
	{
		const FVector3 P = Points[Index];
		const NSimd::FFloat4 Product = TransformRows( Rows, NSimd::Splat( P.x ), NSimd::Splat( P.y ), NSimd::Splat( P.z ), One );
		float32 Values[4];
		NSimd::Store( Values, Product );
		// スカラーの TransformPoint と同じ: w が 0 でも 1 でもないときだけ、w で割る（射影行列）
		const float32 W = Values[3];
		if ( W != 0.0f && W != 1.0f )
		{
			OutPoints[Index] = FVector3( Values[0] / W, Values[1] / W, Values[2] / W );
		}
		else
		{
			OutPoints[Index] = FVector3( Values[0], Values[1], Values[2] );
		}
	}
}
