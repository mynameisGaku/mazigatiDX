// SPDX-License-Identifier: MIT

// 元の添字順の境界球と添字範囲。通常は 1 件 6 DWORD。法線コーン使用時は続く 5 DWORD に軸、内積、面積を置く。
ByteAddressBuffer Meshlets : register(t0);
#if defined(USE_HIERARCHICAL_DEPTH)
// 各段は縦横を半分に切り上げた寸法。元の画素のうち最も遠い通常深度をビットのまま詰める。
ByteAddressBuffer HierarchicalDepth : register(t1);
#endif
// DrawIndexedInstanced の引数を元の順番のまま書く。1 件は 5 DWORD。
RWByteAddressBuffer Arguments : register(u0);

cbuffer MeshletCull : register(b0)
{
	float4 ClipColumns[4]; // ローカルからクリップ座標への行列を列として受け取る。
	uint4 Settings; // x が候補数、y が入力の間隔、zw が縮小前の深度画像の幅と高さ。
	float4 Facing; // P を含む三角形の法線と xyz + w * P の内積が、省く側で正になる。
	float4 FacingMagnitude; // 上の係数を作る積の絶対値の和。
	float RasterError; // 画素格子と viewport の丸めによる頂点ごとの正規化座標誤差。
};

// 球の全体が平面の外にあると証明できる場合だけ省く。
bool IsOutside(float4 sphere, float4 plane, float4 sourceMagnitude)
{
	float normalScale = max(abs(plane.x), max(abs(plane.y), abs(plane.z))); // 法線の長さを求める前に有効な大きさを調べる。
	if (!isfinite(normalScale) || normalScale < 1.0e-18f)
	{
		return false; // 小さな法線を二乗すると、球が届く距離を誤って 0 と見積もる。
	}
	float reach = sphere.w * length(plane.xyz); // 球が平面の内側へ届く最大距離。
	float distance = dot(plane.xyz, sphere.xyz) + plane.w; // 球の中心から平面への符号付き距離。
	// クリップ座標で別々に丸められる二項が打ち消し合う場合も、引き算の前の大きさで余裕を見積もる。
	float magnitude = dot(sourceMagnitude.xyz, abs(sphere.xyz) + sphere.w) + sourceMagnitude.w;
	float margin = max(1.0f, magnitude) * 1.0e-5f;
	return isfinite(distance) && isfinite(reach) && isfinite(magnitude) && distance + reach < -margin;
}

// D3D12 のクリップ範囲（-w <= x,y <= w、0 <= z <= w）とローカルの球を比べる。
bool IsVisible(float4 sphere)
{
	float4 w = ClipColumns[3];
	float4 x = ClipColumns[0];
	float4 y = ClipColumns[1];
	float4 z = ClipColumns[2];
	float4 absW = abs(w); // 各平面の比較で共通する w の誤差の大きさ。
	float4 magnitudeX = absW + abs(x);
	float4 magnitudeY = absW + abs(y);
	return !IsOutside(sphere, w + x, magnitudeX) && !IsOutside(sphere, w - x, magnitudeX)
		&& !IsOutside(sphere, w + y, magnitudeY) && !IsOutside(sphere, w - y, magnitudeY)
		&& !IsOutside(sphere, z, abs(z)) && !IsOutside(sphere, w - z, absW + abs(z));
}

// 球がクリップ面の内側だけにある場合に真。w と z などが同じ方向へ増える場合も、両者の差の平面で測る。
bool IsEntirelyInside(float4 sphere, float4 plane, float clipError)
{
	float center = dot(float4(sphere.xyz, 1.0f), plane); // 平面式の値が正なら内側。
	float reach = sphere.w * dot(abs(plane.xyz), 1.0f); // 平面に最も近い球上の点までの変動幅を外へ見積もる。
	return isfinite(center) && isfinite(reach) && center - reach > clipError;
}

// 元の三角形を切らずに全体がクリップ範囲へ入り、頂点の丸めでも表裏が変わらない場合だけ省く。
bool IsFacingCulledSide(float4 sphere, float4 cone, float minArea)
{
	float axisSquared = dot(cone.xyz, cone.xyz); // 生成時は単位長。欠けた軸や不正な値は使わない。
	if (!all(isfinite(cone)) || cone.w <= 0.0f || cone.w > 1.0f || abs(axisSquared - 1.0f) > 1.0e-4f || !isfinite(minArea) || minArea <= 0.0f)
	{
		return false;
	}
	float3 facing = Facing.xyz + Facing.w * sphere.xyz; // 球の中心での投影の向き。平行投影では定数になる。
	float facingLength = dot(abs(facing), 1.0f); // 長さの上限。微小な値を二乗して 0 に丸めない。
	float axisProjection = dot(cone.xyz * rsqrt(axisSquared), facing);
	float sine = sqrt((1.0f - cone.w) * (1.0f + cone.w)); // 円錐が開く半角の正弦。
	// 軸方向の内積から法線の開き、球内の視線の変化、係数の相殺・演算誤差を引く。
	float3 scale = FacingMagnitude.xyz + FacingMagnitude.w * (abs(sphere.xyz) + sphere.w);
	float facingError = 1.0e-5f * dot(scale, 1.0f) + 1.0e-30f;
	float facingLower = cone.w * axisProjection - sine * facingLength - abs(Facing.w) * sphere.w - facingError;
	if (!isfinite(facingLower) || facingLower <= 0.0f)
	{
		return false;
	}

	float4 span; // ローカルの単位座標のずれに対する、各クリップ成分の変化の上限。
	float4 error; // 球全域でのクリップ変換の丸め。打ち消しが起きる前の絶対値で見積もる。
	[unroll]
	for (uint i = 0; i < 4; ++i)
	{
		float4 column = ClipColumns[i];
		span[i] = dot(abs(column.xyz), 1.0f);
		error[i] = 1.0e-5f * dot(float4(abs(sphere.xyz) + sphere.w, 1.0f), abs(column)) + 1.2e-38f * span[i] + 1.0e-30f; // 頂点の非正規化数が 0 に丸められる幅も含む。
	}
	float centerW = dot(float4(sphere.xyz, 1.0f), ClipColumns[3]); // 球の中心での透視除数。
	float extentW = sphere.w * span.w + error.w; // 球上の全頂点と丸め幅を含む透視除数の変動幅。
	float wMin = centerW - extentW;
	float wMax = centerW + extentW;
	if (!isfinite(wMin) || !isfinite(wMax) || wMin <= 1.0e-12f || wMax >= 1.0e12f)
	{
		return false;
	}
	float4 w = ClipColumns[3]; // 画角と奥行きの各面。数値誤差は、差を取る前の各座標の誤差を足して覆う。
	if (!IsEntirelyInside(sphere, w + ClipColumns[0], error.w + error.x) || !IsEntirelyInside(sphere, w - ClipColumns[0], error.w + error.x)
		|| !IsEntirelyInside(sphere, w + ClipColumns[1], error.w + error.y) || !IsEntirelyInside(sphere, w - ClipColumns[1], error.w + error.y)
		|| !IsEntirelyInside(sphere, ClipColumns[2], error.z) || !IsEntirelyInside(sphere, w - ClipColumns[2], error.w + error.z))
	{
		return false; // 切断後にできる小さな面へは、元の面積の下限を適用できない。
	}

	// 面積を透視除算した後の下限。外積の長さは三角形の面積の 2 倍。
	float projectedArea = (minArea * facingLower) / (wMax * wMax * wMax);
	// 正規化座標の辺の成分はクリップ内で最大 2。球が小さいときは球の直径を投影した上限で締める。
	float edge = min(2.0f, 2.0f * sphere.w * (max(span.x, span.y) + span.w) / wMin);
	float delta = RasterError + (max(error.x, error.y) + error.w) / wMin + 4.0e-6f; // 透視除算、viewport、固定小数点への頂点丸めを合わせる。
	float areaError = 8.0f * delta * (edge + delta); // 頂点ごとに各軸 ±delta のずれを許した外積の最大誤差。
	return isfinite(projectedArea) && isfinite(areaError) && projectedArea > areaError * 1.0001f;
}

#if defined(USE_HIERARCHICAL_DEPTH)
// 球内の全頂点を包む投影範囲を求める。w の符号・近い面・丸めが不確かなときは描画を残す。
bool IsHiddenByDepth(float4 sphere)
{
	float4 center; // 球の中心をクリップ座標に移した値。
	float4 error; // 各クリップ成分の丸め誤差。大きな値の打ち消しと非正規化数を含める。
	[unroll]
	for (uint i = 0; i < 4; ++i)
	{
		float4 column = ClipColumns[i];
		center[i] = dot(float4(sphere.xyz, 1.0f), column);
		error[i] = 1.0e-5f * dot(float4(abs(sphere.xyz) + sphere.w, 1.0f), abs(column)) + 1.2e-38f * dot(abs(column.xyz), 1.0f) + 1.0e-30f;
	}
	float4 w = ClipColumns[3];
	float wMin = center.w - (sphere.w * dot(abs(w.xyz), 1.0f) + error.w); // 頂点が取りうる透視除数の下限。
	if (!all(isfinite(center)) || !all(isfinite(error)) || !isfinite(wMin) || wMin <= 1.0e-12f)
	{
		return false;
	}

	float3 ndc = center.xyz / center.w; // 投影した球の中心。球全体の幅をこの値から測る。
	float3 spread; // 投影された中心から各成分が変動しうる片側の最大幅。
	[unroll]
	for (uint component = 0; component < 3; ++component)
	{
		// 任意の点で (c/w − q) = (c − q*w)/w。投影後の z と w の相関を保ち、遠い球の深度を手前に見積もり過ぎない。
		float3 residual = ClipColumns[component].xyz - ndc[component] * w.xyz;
		float variation = sphere.w * dot(abs(residual), 1.0f); // 球を外接箱で覆い、分子の最大変化を求める。
		float roundoff = 2.0f * (error[component] + abs(ndc[component]) * error.w); // 分子の二項と中心座標の丸めを広い方に含める。
		spread[component] = (variation + roundoff) / wMin + (1.0f + abs(ndc[component])) * 4.0e-6f;
	}
	float closest = ndc.z - spread.z - 1.0e-4f; // 深度補間・D32 の丸めでも同じ深度の面は省かない。
	if (!all(isfinite(ndc)) || !all(isfinite(spread)) || !isfinite(closest) || closest <= 0.0f || closest > 1.0f)
	{
		return false;
	}

	uint2 size = Settings.zw; // 単一サンプルの D32 の全画素。描画の viewport と一致する。
	float2 screen = float2(ndc.x, -ndc.y); // 上から下へ y が増える画素に合わせる。
	float2 uvMin = saturate((screen - spread.xy) * 0.5f + 0.5f); // 描画面内で最も左上に届く点。
	float2 uvMax = saturate((screen + spread.xy) * 0.5f + 0.5f); // 描画面内で最も右下に届く点。
	// ラスタライザーが座標を画素格子に丸めても取りこぼさないよう両端を 1 画素広げる。
	uint2 first = (uint2)clamp(floor(uvMin * size - 1.0f), 0.0f, (float2)(size - 1)) >> 1;
	uint2 last = (uint2)clamp(floor(uvMax * size + 1.0f), 0.0f, (float2)(size - 1)) >> 1;
	uint offset = 0; // 先頭の段は元の 2×2 画素を 1 セルにまとめている。
	size = (size + 1) >> 1;
	[loop]
	while (any(last - first > 1))
	{
		offset += size.x * size.y;
		size = (size + 1) >> 1;
		first >>= 1;
		last >>= 1;
	}
	// 矩形が覆う最大 2×2 セルを全て見る。背景、同一深度、不正な深度が一つでもあれば描く。
	[loop]
	for (uint y = first.y; y <= last.y; ++y)
	{
		[loop]
		for (uint x = first.x; x <= last.x; ++x)
		{
			uint farthest = HierarchicalDepth.Load((offset + y * size.x + x) * 4);
			if (farthest >= asuint(closest))
			{
				return false;
			}
		}
	}
	return true;
}
#endif

[numthreads(64, 1, 1)]
void CullMeshletsCS(uint3 threadId : SV_DispatchThreadID)
{
	uint index = threadId.x; // 元の材質範囲の中の並び。
	if (index >= Settings.x)
	{
		return;
	}
	uint source = index * Settings.y;
	float4 sphere = asfloat(Meshlets.Load4(source));
	uint2 range = Meshlets.Load2(source + 16); // x が添字の先頭、y が添字数。
	uint destination = index * 20;
	bool visible = IsVisible(sphere);
	if (visible && Settings.y > 24)
	{
		float4 cone = asfloat(Meshlets.Load4(source + 24)); // 軸と各面法線の内積の下限。
		float minArea = asfloat(Meshlets.Load(source + 40)); // 最も小さい面の外積長の下限。
		visible = !IsFacingCulledSide(sphere, cone, minArea);
	}
#if defined(USE_HIERARCHICAL_DEPTH)
	if (visible)
	{
		visible = !IsHiddenByDepth(sphere);
	}
#endif
	uint count = visible ? range.y : 0; // 見えない範囲も引数の位置を保ち、描く添字数だけを 0 にする。
	Arguments.Store4(destination, uint4(count, 1, range.x, 0));
	Arguments.Store(destination + 16, 0);
}
