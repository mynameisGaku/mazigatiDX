// SPDX-License-Identifier: MIT

// 元の添字順の境界球と添字範囲。1 件は 6 DWORD。
ByteAddressBuffer Meshlets : register(t0);
// DrawIndexedInstanced の引数を元の順番のまま書く。1 件は 5 DWORD。
RWByteAddressBuffer Arguments : register(u0);

cbuffer MeshletCull : register(b0)
{
	float4 ClipColumns[4]; // ローカルからクリップ座標への行列を列として受け取る。
	uint4 Settings; // x が候補の範囲数。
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

[numthreads(64, 1, 1)]
void CullMeshletsCS(uint3 threadId : SV_DispatchThreadID)
{
	uint index = threadId.x; // 元の材質範囲の中の並び。
	if (index >= Settings.x)
	{
		return;
	}
	uint source = index * 24;
	float4 sphere = asfloat(Meshlets.Load4(source));
	uint2 range = Meshlets.Load2(source + 16); // x が添字の先頭、y が添字数。
	uint destination = index * 20;
	uint count = IsVisible(sphere) ? range.y : 0; // 見えない範囲も引数の位置を保ち、描く添字数だけを 0 にする。
	Arguments.Store4(destination, uint4(count, 1, range.x, 0));
	Arguments.Store(destination + 16, 0);
}
