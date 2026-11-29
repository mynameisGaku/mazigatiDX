#include "Matrix4x4.h"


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
