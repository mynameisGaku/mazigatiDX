// SPDX-License-Identifier: MIT
#include "MaterialNodeText.h"

#include "Library/DebugUI/Common/EditorCulture.h"

FMaterialNodeText NMaterialEditorUI::GetNodeText( EMaterialNodeKind Kind )
{
	using NEditorCulture::Text;
	switch ( Kind )
	{
	case EMaterialNodeKind::Constant:
		return { "定数", Text( "いつも同じ値を出します。成分の数は 1〜4 個です。", "Outputs a fixed value with 1 to 4 components." ) };
	case EMaterialNodeKind::ScalarParameter:
		return { "数のパラメーター", Text( "名前を付けた数です。ゲームやスライダーから、あとで値を変えられます。", "A named number that can be changed later from the game or a slider." ) };
	case EMaterialNodeKind::VectorParameter:
		return { "色・ベクトルのパラメーター", Text( "名前を付けた色やベクトルです。ゲームから、あとで値を変えられます。", "A named color or vector that can be changed later from the game." ) };
	case EMaterialNodeKind::ParameterCollectionScalar:
		return { "共有の数", Text( "複数のマテリアルで共有する数を、コレクションから読みます。", "Reads a number shared by several materials from a parameter collection." ) };
	case EMaterialNodeKind::ParameterCollectionVector:
		return { "共有の色・ベクトル", Text( "複数のマテリアルで共有する色やベクトルを、コレクションから読みます。", "Reads a color or vector shared by several materials from a parameter collection." ) };
	case EMaterialNodeKind::TextureSample:
		return { "画像", Text( "画像の、UV の位置の色を読みます。UV をつながなければ、面の UV を使います。", "Reads the color of a texture at the UV. Uses the surface UV when unlinked." ) };
	case EMaterialNodeKind::TextureSampleTiled:
		return { "繰り返す画像", Text( "画像を繰り返して読みます。タイル状に並べても、継ぎ目がぼやけにくい読み方です。", "Reads a repeating texture without blurring at the tile borders." ) };
	case EMaterialNodeKind::TexCoord:
		return { "UV 座標", Text( "面の UV を出します。左上が (0, 0)、右下が (1, 1) です。", "Outputs the UV: (0, 0) at the top left, (1, 1) at the bottom right." ) };
	case EMaterialNodeKind::Time:
		return { "時刻", Text( "経過した秒を出します。動く模様に使います。", "Outputs the elapsed seconds. Use it for animation." ) };
	case EMaterialNodeKind::Size:
		return { "大きさ", Text( "描く矩形か画面の大きさを、画素で出します。", "Outputs the size of the rectangle or the screen in pixels." ) };
	case EMaterialNodeKind::HoverAmount:
		return { "ホバーの度合い", Text( "ポインターが乗っていると 1 に、離れると 0 に近づきます。", "Approaches 1 while the pointer is over the widget, 0 otherwise." ) };
	case EMaterialNodeKind::PressAmount:
		return { "押された度合い", Text( "押している間は 1 に、離すと 0 に近づきます。", "Approaches 1 while the widget is pressed, 0 otherwise." ) };
	case EMaterialNodeKind::Value01:
		return { "部品の値", Text( "スライダーやプログレスバーの値を、0〜1 で出します。", "Outputs the value of a slider or progress bar as 0 to 1." ) };
	case EMaterialNodeKind::Enabled:
		return { "使えるか", Text( "部品が使えるときは 1、使えないときは 0 を出します。", "Outputs 1 when the widget is enabled, 0 when it is disabled." ) };
	case EMaterialNodeKind::VertexColor:
		return { "頂点の色", Text( "頂点に付いた色を出します。粒子では、その粒子の色です。", "Outputs the vertex color. For particles, the color of the particle." ) };
	case EMaterialNodeKind::WorldPosition:
		return { "ワールドの位置", Text( "いま描いている点の、ワールドでの位置を出します。", "Outputs the world position of the point being drawn." ) };
	case EMaterialNodeKind::WorldNormal:
		return { "ワールドの法線", Text( "面の外向きの向きを、ワールドの向きで出します。", "Outputs the outward direction of the surface in world space." ) };
	case EMaterialNodeKind::CameraVector:
		return { "カメラへの向き", Text( "面からカメラへ向かう、長さ 1 の向きを出します。", "Outputs the unit direction from the surface to the camera." ) };
	case EMaterialNodeKind::WorldTangent:
		return { "接線", Text( "面に沿って、UV の U が増える向きを出します。", "Outputs the direction along the surface in which U increases." ) };
	case EMaterialNodeKind::WorldBitangent:
		return { "従接線", Text( "面に沿って、UV の V が増える向きを出します。", "Outputs the direction along the surface in which V increases." ) };
	case EMaterialNodeKind::OpaqueThickness:
		return { "後ろの物までの長さ", Text( "この面から、視線の先にある不透明な物までの長さを出します。水の深さや霧に使います。", "Outputs the distance from this surface to the opaque object behind it. Use it for water depth or fog." ) };
	case EMaterialNodeKind::SceneColor:
		return { "画面の色", Text( "描き終わった画面の色を読みます。", "Reads the color of the rendered scene." ) };
	case EMaterialNodeKind::SceneDepth:
		return { "画面の深度", Text( "画面の点の、カメラからの距離を読みます。", "Reads the distance from the camera at a point of the screen." ) };
	case EMaterialNodeKind::ParticleLife:
		return { "粒子の寿命の位置", Text( "粒子が生まれたときに 0、消えるときに 1 になります。", "0 when the particle is born, 1 when it disappears." ) };
	case EMaterialNodeKind::ParticleAge:
		return { "粒子の経過秒", Text( "粒子が生まれてからの秒を出します。", "Outputs the seconds since the particle was born." ) };
	case EMaterialNodeKind::ParticleRandom:
		return { "粒子ごとの乱数", Text( "粒子ごとに違う、0〜1 の数を出します。消えるまで変わりません。", "Outputs a number from 0 to 1 that differs per particle and stays the same for its life." ) };
	case EMaterialNodeKind::ParticleSpeed:
		return { "粒子の速さ", Text( "粒子が 1 秒に進む長さを出します。", "Outputs the distance the particle travels per second." ) };
	case EMaterialNodeKind::Add:
		return { "足し算", Text( "A と B を足します。色に使うと明るくなります。", "Adds A and B. Brightens colors." ) };
	case EMaterialNodeKind::Subtract:
		return { "引き算", Text( "A から B を引きます。", "Subtracts B from A." ) };
	case EMaterialNodeKind::Multiply:
		return { "掛け算", Text( "A と B を掛けます。色に明るさや色合いを付けるときに使います。", "Multiplies A by B. Use it to scale brightness or tint a color." ) };
	case EMaterialNodeKind::Divide:
		return { "割り算", Text( "A を B で割ります。", "Divides A by B." ) };
	case EMaterialNodeKind::Min:
		return { "小さい方", Text( "A と B の、小さい方を出します。", "Outputs the smaller of A and B." ) };
	case EMaterialNodeKind::Max:
		return { "大きい方", Text( "A と B の、大きい方を出します。", "Outputs the larger of A and B." ) };
	case EMaterialNodeKind::Power:
		return { "累乗", Text( "Base を Exponent 回掛けた値です。大きくすると、明暗の差が強くなります。", "Raises Base to Exponent. Larger exponents increase contrast." ) };
	case EMaterialNodeKind::Mod:
		return { "余り", Text( "A を B で割った余りを出します。繰り返す模様に使います。", "Outputs the remainder of A divided by B. Use it for repeating patterns." ) };
	case EMaterialNodeKind::Step:
		return { "しきい値で切る", Text( "Value が Edge 以上なら 1、小さければ 0 を出します。", "Outputs 1 when Value is at least Edge, otherwise 0." ) };
	case EMaterialNodeKind::Dot:
		return { "内積", Text( "2 つの向きがそろうほど大きい数を出します。", "Outputs the dot product: larger when the two directions align." ) };
	case EMaterialNodeKind::Distance:
		return { "距離", Text( "A と B の間の距離を出します。", "Outputs the distance between A and B." ) };
	case EMaterialNodeKind::Lerp:
		return { "混ぜる", Text( "Alpha が 0 なら A、1 なら B、その間なら混ざった値を出します。", "Blends from A (Alpha 0) to B (Alpha 1)." ) };
	case EMaterialNodeKind::Clamp:
		return { "範囲に収める", Text( "Value を、Min から Max の間に収めます。", "Limits Value to the range from Min to Max." ) };
	case EMaterialNodeKind::SmoothStep:
		return { "なめらかに切り替える", Text( "Value が Min から Max へ進む間に、0 から 1 へなめらかに変わります。", "Changes smoothly from 0 to 1 as Value goes from Min to Max." ) };
	case EMaterialNodeKind::Abs:
		return { "絶対値", Text( "負の数を、正の数にします。", "Makes negative numbers positive." ) };
	case EMaterialNodeKind::Saturate:
		return { "0〜1 に収める", Text( "0 より小さい値を 0 に、1 より大きい値を 1 にします。", "Limits the value to 0 to 1." ) };
	case EMaterialNodeKind::OneMinus:
		return { "反転", Text( "1 から引きます。0〜1 の明暗を入れ替えます。", "Subtracts from 1. Inverts a 0 to 1 value." ) };
	case EMaterialNodeKind::Negate:
		return { "符号の反転", Text( "正と負を入れ替えます。", "Flips the sign." ) };
	case EMaterialNodeKind::Sin:
		return { "サイン", Text( "-1 と 1 の間を波のように行き来します。Time をつなぐと揺れます。", "Oscillates between -1 and 1. Link Time to make it swing." ) };
	case EMaterialNodeKind::Cos:
		return { "コサイン", Text( "Sin と同じ形の波で、1 から始まります。", "The same wave as Sin, starting from 1." ) };
	case EMaterialNodeKind::Frac:
		return { "小数部分", Text( "整数の部分を取り除きます。0〜1 の繰り返しになります。", "Removes the integer part, giving a repeating 0 to 1." ) };
	case EMaterialNodeKind::Floor:
		return { "切り捨て", Text( "小数を切り捨てます。段の付いた値になります。", "Rounds down, giving stepped values." ) };
	case EMaterialNodeKind::Ceil:
		return { "切り上げ", Text( "小数を切り上げます。", "Rounds up." ) };
	case EMaterialNodeKind::Sqrt:
		return { "平方根", Text( "平方根を出します。", "Outputs the square root." ) };
	case EMaterialNodeKind::Length:
		return { "長さ", Text( "ベクトルの長さを、1 つの数で出します。", "Outputs the length of a vector as a single number." ) };
	case EMaterialNodeKind::Normalize:
		return { "長さを 1 にする", Text( "向きを変えずに、長さを 1 にします。", "Keeps the direction and makes the length 1." ) };
	case EMaterialNodeKind::Append:
		return { "成分を並べる", Text( "値を順に並べて、1 つのベクトルにします。合わせて 4 成分までです。", "Joins the inputs into one vector of up to 4 components." ) };
	case EMaterialNodeKind::Mask:
		return { "成分を取り出す", Text( "xy や a などの成分だけを取り出します。取り出す成分は、ノードの設定で選びます。", "Picks components such as xy or a, chosen in the node settings." ) };
	case EMaterialNodeKind::Panner:
		return { "UV を流す", Text( "UV を時間とともにずらします。流れる模様に使います。", "Moves the UV over time. Use it for flowing patterns." ) };
	case EMaterialNodeKind::Tiling:
		return { "UV を繰り返す", Text( "UV を何倍かにして、模様を繰り返します。ずらすこともできます。", "Scales and offsets the UV to repeat a pattern." ) };
	case EMaterialNodeKind::Noise:
		return { "ノイズ", Text( "なめらかなむらを 0〜1 で出します。Scale が大きいほど細かくなります。", "Outputs smooth random variation from 0 to 1. Larger Scale is finer." ) };
	case EMaterialNodeKind::Checker:
		return { "市松模様", Text( "0 と 1 が交互に並ぶ模様を出します。", "Outputs alternating squares of 0 and 1." ) };
	case EMaterialNodeKind::Fresnel:
		return { "縁の強さ", Text( "面を斜めから見る所ほど 1 に近づきます。縁を光らせるときに使います。", "Approaches 1 where the surface is seen at a grazing angle. Use it for rim glow." ) };
	case EMaterialNodeKind::NormalMap:
		return { "法線マップ", Text( "法線マップの色を、面の凹凸の向きに直します。Normal のピンへつなぎます。", "Converts a normal map color to a surface direction. Link it to a Normal pin." ) };
	case EMaterialNodeKind::SubstrateSlab:
		return { "層", Text( "色・粗さ・塗膜などを持つ、1 つの表面の層を作ります。", "Makes one surface layer with color, roughness, coating and more." ) };
	case EMaterialNodeKind::SubstrateMix:
		return { "層を横に混ぜる", Text( "2 つの層を、Mix の割合で混ぜます。金属とさびの混在などに使います。", "Blends two layers side by side by Mix, such as metal and rust." ) };
	case EMaterialNodeKind::SubstrateLayer:
		return { "層を縦に重ねる", Text( "Bottom の上に Top を重ねます。塗装やニスなどに使います。", "Puts Top over Bottom, such as paint or varnish." ) };
	case EMaterialNodeKind::LocalPosition:
		return { "物の中の位置", Text( "物を配置する前の位置を出します。物を動かしても、模様がずれません。", "Outputs the position before placement, so patterns follow the object." ) };
	case EMaterialNodeKind::Noise3D:
		return { "立体のノイズ", Text( "位置から決まるなめらかなむらを 0〜1 で出します。UV の継ぎ目が出ません。", "Outputs smooth variation from a 3D position, without UV seams." ) };
	case EMaterialNodeKind::Noise3DNormal:
		return { "立体のノイズの凹凸", Text( "立体のノイズから、面の凹凸の向きを作ります。Normal のピンへつなぎます。", "Makes bumps from 3D noise. Link it to a Normal pin." ) };
	case EMaterialNodeKind::TravelingWaves:
		return { "進む波", Text( "波で動かす量を出します。WorldPositionOffset へつなぐと、水面や旗のように揺れます。", "Outputs wave movement. Link it to WorldPositionOffset for water or flags." ) };
	case EMaterialNodeKind::LocalNormal:
		return { "物の中の法線", Text( "物を配置する前の、面の外向きの向きを出します。", "Outputs the surface direction before placement." ) };
	case EMaterialNodeKind::LocalNormalToWorld:
		return { "法線をワールドへ", Text( "配置前の向きを、ワールドの向きに直します。Normal のピンへつなぐ前に使います。", "Converts a direction before placement to world space, for a Normal pin." ) };
	case EMaterialNodeKind::GlassTransmission:
		return { "ガラスの透過", Text( "後ろの景色が、屈折して透ける光を出します。Transmission のピンへつなぎます。", "Outputs the refracted light seen through glass. Link it to the Transmission pin." ) };
	default:
		return {};
	}
}

const char* NMaterialEditorUI::GetPinDescription( const char* PinName )
{
	struct FPinText
	{
		const char* Name;
		const char* Japanese;
		const char* English;
	};
	static const FPinText Table[] = {
		{ "Color", "出力の色。", "The output color." },
		{ "BaseColor", "表面の色。金属では、反射の色になります。", "The surface color. For metals, the color of reflections." },
		{ "DiffuseColor", "層の色。金属では、反射の色になります。", "The layer color. For metals, the color of reflections." },
		{ "Emissive", "自分で光る色。周りの光に関係なく足されます。", "Light emitted by the surface, added regardless of lighting." },
		{ "Opacity", "不透明度。0 で透明、1 で不透明です。", "0 is transparent, 1 is opaque." },
		{ "Roughness", "粗さ。0 で鏡のように、1 でつや消しになります。", "0 is mirror-like, 1 is matte." },
		{ "Metallic", "金属らしさ。普通は、金属なら 1、それ以外は 0 にします。", "Usually 1 for metals and 0 for everything else." },
		{ "Specular", "金属でない面の、反射の強さ。普通は 0.5 のままで使います。", "Reflection strength of non-metals. Usually left at 0.5." },
		{ "F0", "金属でない面を正面から見たときの、反射の色。", "Reflection color of non-metals seen head-on." },
		{ "Normal", "面の向き（ワールド）。NormalMap などをつなぐと、凹凸が付きます。", "The surface direction in world space. Link NormalMap to add bumps." },
		{ "WorldPositionOffset", "頂点を動かす量（ワールドの長さ）。画像のノードはつなげません。", "How far to move the vertex in world units. Texture nodes cannot be linked." },
		{ "Surface", "表面の層。SubstrateSlab などをつなぎます。", "The surface layer. Link SubstrateSlab or similar." },
		{ "Transmission", "後ろから透けて来る光。GlassTransmission をつなぎます。", "Light coming through from behind. Link GlassTransmission." },
		{ "ClearCoat", "上に重ねる、透明な塗膜の強さ（0〜1）。", "Strength of the clear coating on top, 0 to 1." },
		{ "ClearCoatRoughness", "透明な塗膜の粗さ（0〜1）。", "Roughness of the clear coating, 0 to 1." },
		{ "Subsurface", "光が中へ回り込む色。肌・ろう・葉などに使います。", "Color of light scattering inside, for skin, wax or leaves." },
		{ "Anisotropy", "光沢の伸び（-1〜1）。磨いた金属や髪に使います。", "Stretch of highlights from -1 to 1, for brushed metal or hair." },
		{ "ThinFilm", "薄い膜の虹色（0〜1）。シャボン玉や油膜に使います。", "Iridescence from 0 to 1, for bubbles or oil." },
		{ "Transmittance", "通り抜ける光の色。白で無色透明、黒で通しません。", "Color of the light passing through. White is clear, black blocks it." },
		{ "Coverage", "上の層が覆う割合（0〜1）。", "How much the top layer covers, 0 to 1." },
		{ "Octaves", "重ねる層の数（1〜8）。増やすほど、細部が出ます。", "Number of layers from 1 to 8. More layers add detail." },
		{ "Lacunarity", "層ごとに、細かさを何倍にするか。", "How much finer each layer is." },
		{ "Gain", "層ごとに、強さを何倍にするか。", "How strong each layer is compared with the one before." },
		{ "Amplitude", "いちばん長い波の高さ (m)。", "Height of the longest wave (m)." },
		{ "Wavelength", "いちばん長い波の、山から山までの長さ (m)。", "Crest-to-crest length of the longest wave (m)." },
		{ "Steepness", "波のとがり方。0 でなだらか、1 で山がとがります。", "0 is smooth, 1 has sharp crests." },
		{ "Direction", "波が進む向き（度）。", "Direction the waves travel (deg)." },
		{ "Spread", "波の向きの広がり（度）。", "Spread of the wave directions (deg)." },
		{ "Speed", "波の速さの倍率。0 で止まります。", "Speed multiplier. 0 stops the waves." },
		{ "Spacing", "頂点の間隔。粗い形では、この間隔より細かい波を弱めます。0 なら使いません。", "Vertex spacing, used to weaken waves too small for the mesh. 0 disables it." },
		{ "Up", "波の高さの向き。つながなければ、真上です。", "The direction of wave height. Straight up when unlinked." },
		{ "IOR", "屈折率。水は約 1.33、ガラスは約 1.52 です。", "Index of refraction: about 1.33 for water, 1.52 for glass." },
		{ "Thickness", "板の厚み。SphereRadius が 0 のときに使います。", "Thickness of the sheet, used when SphereRadius is 0." },
		{ "SphereRadius", "球の半径（ワールドの長さ）。描く球に合わせます。板なら 0 にします。", "Radius of the sphere in world units. Use 0 for a flat sheet." },
		{ "ReferenceDistance", "Transmittance の色になるまでに、光が進む長さ。", "The distance at which light takes the Transmittance color." },
		{ "Exponent", "大きいほど、変化が急になります。", "Larger values make the change sharper." },
		{ "Strength", "凹凸の強さ。0 で平らになります。", "Strength of the bumps. 0 is flat." },
	};
	const FString Name( PinName );
	for ( const FPinText& Pin : Table )
	{
		if ( Name == Pin.Name )
		{
			return NEditorCulture::Text( Pin.Japanese, Pin.English );
		}
	}
	return nullptr;
}
