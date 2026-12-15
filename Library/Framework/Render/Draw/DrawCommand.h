// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Render/SceneBloom.h"
#include "Library/Core/Render/SceneExposure.h"
#include "Library/Core/Render/DrawVertex3D.h"

#include "Library/Core/Collection/Array.h"
#include "Library/Core/Render/DrawSpan.h"
#include "Library/Core/Memory/Memory.h"
#include "Library/Core/Types/TypeDefinition.h"
#include "Library/Core/Types/TypeTraits.h"

//=============================================================================
// 描画コマンド（描画の「記録」）
//   描画を「今すぐ DxLib を呼ぶ」のではなく、「何を描くか」というデータ（描画コマンド）として溜めておき、あとでまとめて実行する。
//
//   なぜ: DxLib の描画関数は、複数のスレッドから同時に呼べない（描画先・カメラ・ブレンドモード・頂点の溜め場所がプロセスに 1 つで、
//   DX_THREAD_SAFE も無効。Direct3D 11 のデバイスコンテキストも 1 つのスレッドからしか使えない。モデル（MV1）の行列や
//   アニメーション時間もハンドルに書き込む状態）。
//   一方、「何を描くか」を決める計算（ワールド座標からの変換・視錐台カリング・LOD の選択・行列の合成・アニメーション時間・
//   文字列の整形）は、スレッドごとに独立に行える。
//
//     記録（並列、ジョブのワーカーで）: 描画システム（FDrawContext） -> 描画コマンドの並び
//     実行（直列、メインスレッドだけ）: IDrawExecutor が、記録された順番に DxLib を呼ぶ
//
//   実行の順番は記録の順番そのまま（描画システム自身が決める順序で、スレッドの数や実行の順番には依存しない）なので、
//   重なり（2D の前後・3D の半透明の順番）も含めた描画結果は、ふつうに DxLib を呼んだときと同じになる。
//
//   形式: 4 バイト(1 ワード)単位の並び。コマンド 1 つ = ヘッダ 1 ワード + 種類ごとのデータ（FDraw...Data）。
//     ヘッダ = 種類(8bit) | フラグ(8bit) | コマンド全体のワード数(16bit)
//     種類ごとに必要な大きさだけ使うので、2D の四角形は 28 バイト、3D のモデル（行列つき）は 64 バイト。文字列はコマンドの後ろに続ける。
//=============================================================================

enum class EDrawCommand : uint8
{
	// 2D（画面座標）
	Box,        // FDrawBoxData。Fill なら塗りつぶし
	Circle,     // FDrawCircleData。Fill なら塗りつぶし
	Line,       // FDrawLineData
	Text,       // FDrawTextData + 文字列（'\0' 終端、4 バイト境界まで 0 で埋める）
	Sprite,     // FDrawSpriteData。FlipX / FlipY
	Blend,      // FDrawBlendData。以降のブレンドモードを変える
	// 3D（ワールド座標。カメラ・ライト・Zバッファは、呼び出し側が決めたものを使う）
	Line3D,         // FDrawLine3DData
	Triangle3D,     // FDrawTriangle3DData。Fill なら塗りつぶし
	Sphere3D,       // FDrawSphere3DData。Fill なら塗りつぶし
	Capsule3D,      // FDrawCapsule3DData。Fill なら塗りつぶし
	Cube3D,         // FDrawCube3DData（軸に平行な直方体）。Fill なら塗りつぶし
	Billboard3D,    // FDrawBillboard3DData。FlipX / FlipY
	WorldMatrix,    // FDrawMatrixData。以降の 3D 図形（Line3D〜Cube3D）のローカル -> ワールド変換（SetTransformToWorld）
	Model3D,        // FDrawModelData。MV1 モデルを、行列をセットして描画する（アニメーション時間も指定できる）
	// 追加（上のコマンドの形式は変えていない）
	SpriteRect,     // FDrawSpriteRectData。画像の一部分（スプライトシートの 1 コマなど）を、拡大率・回転・基準点を指定して描く。FlipX / FlipY
	Bright,         // FDrawBrightData。以降の描画に掛ける色（SetDrawBright。白 = そのまま）
	TextFont,       // FDrawTextFontData + 文字列。フォントの指定・縁取り・左右の位置揃え（AlignCenter / AlignRight）ができる文字列
	ModelAnim,      // FDrawModelAnimData。次の Model3D で描くモデルに付けたアニメーション 1 つの、再生時間とブレンド率
	Quad3D,         // FDrawQuad3DData。画像を貼った 3D の四角形（カメラの方を向くビルボード・Y 軸だけ回るビルボード・向きが固定の板）
	Mesh3D,         // FDrawMeshData。頂点バッファ・インデックスバッファの三角形（編集メッシュ）。行列をセットして描く。TwoSided なら、裏も描く
	Ribbon3D,       // FDrawRibbonData + 経路の点。カメラへ面を向ける帯。既存の命令番号は変更しない
	MaterialQuad3D, // FDrawMaterialQuadData。画像とマスクを使う材質付きの 3D 四角形
	MaterialRibbon3D, // FDrawMaterialRibbonData + 材質付き経路の点。画像とマスクを使う 3D の帯
	DistortedMaterialQuad3D, // FDrawDistortedMaterialQuadData。ノイズ画像でUVをゆがめる材質付き四角形
	// FDrawDistortedMaterialRibbonDataと点ごとの変位値で、材質付き帯のUVをゆがめる。
	DistortedMaterialRibbon3D,
	// FDrawMaterialMeshDataと頂点・indexを所有コピーした材質メッシュ。
	MaterialMesh3D,
	// FDrawModelMaterialDataを使い、選択材質以外の通常描画も保つモデル命令。
	ModelMaterial3D,
	// 2D の図形の追加（上のコマンドの形式は変えていない。座標は float32 で持ち、なめらかでない描き方では実行のときに四捨五入する）
	Pixel,          // FDrawPixelData
	Triangle,       // FDrawTriangleData。Fill なら塗りつぶし。AntiAlias ならなめらかに描く（DrawTriangleAA。Thickness は枠の太さ）
	Quad,           // FDrawQuadData。Fill / AntiAlias は Triangle と同じ
	Oval,           // FDrawOvalData。Fill / AntiAlias は Triangle と同じ
	RoundBox,       // FDrawRoundBoxData。Fill / AntiAlias は Triangle と同じ
	BoxAA,          // FDrawBoxAAData。Fill なら塗りつぶし（DrawBoxAA）
	CircleAA,       // FDrawCircleAAData。Fill なら塗りつぶし（DrawCircleAA）
	LineAA,         // FDrawLineAAData（DrawLineAA）
	// 2D の画像の描画の追加（上のコマンドの形式は変えていない。座標は float32、画像は Handle で指定する）
	Image,            // FDrawImageData。FlipX / FlipY（DrawGraphF / DrawReverseGraphF）
	ImageStretch,     // FDrawImageStretchData（DrawExtendGraphF）
	ImageQuad,        // FDrawImageQuadData（DrawModiGraphF）
	ImagePart,        // FDrawImagePartData。FlipX / FlipY（DrawRectGraphF）
	ImagePartStretch, // FDrawImagePartStretchData（DrawRectExtendGraphF）
	ImagePartQuad,    // FDrawImagePartQuadData（DrawRectModiGraphF）
	SpritePivot,      // FDrawSpritePivotData。FlipX / FlipY（DrawRotaGraph3F）
	Tile,             // FDrawTileData（DrawTile）
	CircleGauge,      // FDrawCircleGaugeData。FlipX / FlipY（DrawCircleGaugeF）
	// 描画状態の追加（上のコマンドの形式は変えていない。どれも、オブジェクトの分（1 つの Execute）が終わると、元に戻る）
	CustomBlend,      // FDrawCustomBlendData（SetDrawCustomBlendMode）
	AddColor,         // FDrawAddColorData（SetDrawAddColor。描く色に足す色）
	AlphaTest,        // FDrawAlphaTestData（SetDrawAlphaTest）
	Filter,           // FDrawFilterData（SetDrawMode）
	PushClip,         // FDrawClipData。いまのクリップ範囲との共通部分を、新しい範囲にする（SetDrawArea）
	PopClip,          // FDrawPopClipData。1 つ前のクリップ範囲に戻す
	Transform2D,      // FDrawMatrixData。2D の描画に掛かる変換（SetTransformTo2D）
	// 描画先の追加（上のコマンドの形式は変えていない。描画先は、実行の終わりで元に戻る）
	PushTarget,       // FDrawTargetData、共有深度の FDrawTargetWithDepthData、光のにじみや露出を指定する FDrawTargetWithBloomData・FDrawTargetWithExposureData。描画先を、描き込める画像（レンダーターゲット）に替える（SetDrawScreen）。替えた先は、クリップなし・2D の変換なしから始まる
	PopTarget,        // FDrawPopTargetData。1 つ前の描画先に戻す（クリップ・2D の変換も、替える前に戻る）
	Clear,            // FDrawClearData。いまの描画先の全体を、色（アルファつき）で塗りつぶす（ClearDrawScreen。クリップ範囲に関係なく全体）
	CopyScreen,       // FDrawCopyScreenData。いまの描画先の矩形を、画像（矩形と同じ大きさ）へ写す（GetDrawScreenGraph）
	// 画像の処理とマスクの追加（上のコマンドの形式は変えていない。画像の処理は、描画先・クリップ・ブレンドなどの状態に関係しない。マスクは、実行の終わりで元に戻る）
	ImageFilter,      // FDrawImageFilterData。画像にフィルターを掛ける（GraphFilter / GraphFilterBlt / GraphFilterRectBlt）
	ImageBlend,       // FDrawImageBlendData。2 枚の画像を混ぜて、画像へ出す（GraphBlendBlt / GraphBlend）
	PushMask,         // FDrawMaskData。以降の描画を、マスクの画像の値で薄める（SetMaskScreenGraph）。替えた先の描画先は、マスクなしから始まる
	PopMask,          // FDrawPopMaskData。1 つ前のマスクに戻す
	// 文字の追加（上のコマンドの形式は変えていない）
	TextStyled,       // FDrawTextStyledData + 文字列。拡大・回転・縦書き・小数の位置・基準点つきの文字列（DrawRotaStringFToHandle）
	// カメラの追加（上のコマンドの形式は変えていない）
	PushCamera,       // FDrawCameraData。以降の 3D の描画のカメラを替える（SetCameraPositionAndTargetAndUpVec・SetupCamera_Perspective / Ortho など）
	PopCamera,        // FDrawPopCameraData。1 つ前のカメラに戻す
	// 3D の描画状態の追加（上のコマンドの形式は変えていない。ClearDepth 以外は、オブジェクトの分（1 つの Execute）が終わると、元に戻る）
	Depth,            // FDrawDepthData。深度バッファの使い方（SetUseZBuffer3D / SetWriteZBuffer3D / SetZBufferCmpType3D / SetZBias3D）
	Culling,          // FDrawCullingData。ポリゴンの裏表の描き分け（SetUseBackCulling）
	TextureAddress,   // FDrawTextureAddressData。画像の外側の貼り方（SetTextureAddressModeUV）
	TextureTransform, // FDrawTextureTransformData。画像の貼る位置・拡大・回転（SetTextureAddressTransform / ResetTextureAddressTransform）
	Fog,              // FDrawFogData。距離によるフォグ（SetFogEnable / SetFogMode / SetFogColor / SetFogStartEnd / SetFogDensity）
	HeightFog,        // FDrawFogData。高さによるフォグ（SetVerticalFogEnable / SetVerticalFogMode / SetVerticalFogColor / SetVerticalFogStartEnd / SetVerticalFogDensity）
	Anisotropy,       // FDrawAnisotropyData。異方性フィルタリングの強さ（SetMaxAnisotropy）
	ClearDepth,       // FDrawClearDepthData。いまの描画先の深度バッファを、全体消す（ClearDrawScreenZBuffer。溜まった 3D を先に描き出してから）
	PushWorldMatrix,  // FDrawMatrixData。いまの 3D 図形の変換に、この変換を掛けて（自分 -> 親の順）積む（SetTransformToWorld）
	PopWorldMatrix,   // FDrawPopWorldMatrixData。1 つ前の 3D 図形の変換に戻す
	// ライティング（光）の追加（上のコマンドの形式は変えていない。どれも、オブジェクトの分（1 つの Execute）が終わると、元に戻る）
	UseLighting,      // FDrawUseLightingData。光の計算をするか（SetUseLighting）
	DefaultLight,     // FDrawDefaultLightData。DxLib に最初からある 1 つのライトの入り切り（SetLightEnable）
	AmbientLight,     // FDrawAmbientLightData。全体の環境光（SetGlobalAmbientLight）
	SurfaceMaterial,  // FDrawSurfaceMaterialData。面の材質（SetMaterialParam / SetMaterialUseVertDifColor / SetMaterialUseVertSpcColor）
	LightingOptions,  // FDrawLightingOptionsData。光の計算の仕方（SetUseSpecular / SetUsePixelLighting / SetUseHalfLambertLighting / SetUseLightAngleAttenuation）
	PushLight,        // FDrawLightData。ライトを 1 つ足す（CreateDirLightHandle / CreatePointLightHandle / CreateSpotLightHandle）
	PopLight,         // FDrawPopLightData。いちばん新しく足したライトを外す（DeleteLightHandle）
	// 3D 図形の追加（上のコマンドの形式は変えていない）
	Pixel3D,          // FDrawPixel3DData（DrawPixel3D）
	Cone3D,           // FDrawCone3DData。Fill なら塗りつぶし（DrawCone3D）
	BillboardPivot3D, // FDrawBillboardPivot3DData。FlipX / FlipY（DrawBillboard3D。画像の中の基準点を決められる）
	BillboardQuad3D,  // FDrawBillboardQuad3DData（DrawModiBillboard3D）
	Sprite3D,         // FDrawSprite3DData。FlipX / FlipY（DrawRotaGraph3D）
	SpriteStretch3D,  // FDrawSpriteStretch3DData（DrawExtendGraph3D）
	SpritePivot3D,    // FDrawSpritePivot3DData。FlipX / FlipY（DrawRota2Graph3D）
	Primitive3D,      // FDrawPrimitive3DData + 頂点（FDrawVertex3D）+ インデックス（uint16）。頂点の並びを、点・線・三角形として描く（DrawPrimitive3D / DrawPrimitiveIndexed3D）
	// 頂点バッファ・インデックスバッファの追加（上のコマンドの形式は変えていない）
	PrimitiveBuffer3D, // FDrawPrimitiveBuffer3DData。GPU に置いた頂点（とインデックス）の一部を、点・線・三角形として描く（DrawPrimitive3D_UseVertexBuffer2 / DrawPrimitiveIndexed3D_UseVertexBuffer2）
	// シャドウマップの追加（上のコマンドの形式は変えていない）
	BeginShadowMap,   // FDrawBeginShadowMapData。以降の 3D の描画を、画面でなくシャドウマップ（影の絵）へ描く（SetShadowMapLightDirection / SetShadowMapDrawArea / ResetShadowMapDrawArea / SetShadowMapAdjustDepth / ShadowMap_DrawSetup）
	EndShadowMap,     // FDrawEndShadowMapData。シャドウマップへの描画を終えて、元の描画先・カメラへ戻す（ShadowMap_DrawEnd）
	UseShadowMap,     // FDrawUseShadowMapData。シャドウマップを、影を受ける描画に使う（SetUseShadowMap。スロット 0〜2）
	PreviewShadowMap, // FDrawPreviewShadowMapData。シャドウマップの中身（深度）を、画面の矩形に描く（TestDrawShadowMap）
	// シェーダーの追加（上のコマンドの形式は変えていない）
	UseShader,         // FDrawUseShaderData。頂点シェーダー / ピクセルシェーダーを、シェーダーで描く命令に使わせる（SetUseVertexShader / SetUsePixelShader）
	ShaderConstants,   // FDrawShaderConstantsData + 定数の中身（4 バイト単位）。シェーダーの定数バッファの中身を替えて、スロットに置く（Create / Update / SetShaderConstantBuffer）
	ShaderTexture,     // FDrawShaderTextureData。シェーダーが読む画像を、段に置く（SetUseTextureToShader）
	PrimitiveShader3D, // FDrawPrimitiveShader3DData + 頂点（FDrawShaderVertex3D）+ インデックス（uint16）。シェーダーで、3D の頂点の並びを描く（DrawPrimitive3DToShader / DrawPrimitiveIndexed3DToShader）
	ShaderRect,        // FDrawShaderRectData。画素の座標の矩形を、組み込みの頂点シェーダー（利用者のピクセルシェーダーに、色と画像の座標を渡す）で描く
	// 描画先の追加（上のコマンドの形式は変えていない）
	ShaderOutputTarget, // FDrawShaderOutputTargetData。ピクセルシェーダーの 2 つ目以降の出力（SV_Target1〜7）を書く描画先を決める（SetRenderTargetToShader）
	// モデルのアニメーションの追加（上のコマンドの形式は変えていない）
	ModelAnimFrame,     // FDrawModelAnimFrameData。次の Model3D で描くモデルに付けたアニメーション 1 つの、フレーム（骨）ごとのブレンド率（MV1SetAttachAnimBlendRateToFrame。ModelAnim のあとに記録する）
	// 通常モデルを一度描く間だけ骨poseを適用し、直後に元へ戻す命令。
	ModelFramePose3D,
	// シェーダーで描く 3D の四角形の追加（上のコマンドの形式は変えていない）
	ShaderQuad3D,       // FDrawShaderQuad3DData。ワールドの四角形（Quad3D と同じ向きの決め方）を、利用者のピクセルシェーダーで描く（組み込みの頂点シェーダーが、色・画像の座標・四角形ごとの 4 つの数を渡す。Handle は使わない）
	BeginScene3D, // payloadなし。明示的な並べ替え範囲を開始する。入れ子は不可。
	EndScene3D, // payloadなし。現在の並べ替え範囲を閉じる。
	SceneDrawKey3D, // FDrawSceneKeyData。直後の固定長3D描画の分類と奥行き。
	SharedShaderMesh3D, // 通常は範囲に付いた単一形状。MeshIndex 付きは資源表の番号を1ワードで渡す。
	ModelPoseSnapshot3D, // 固定データなし。現在のWorldで実行範囲の不変モデル姿勢を描く。
	Dispatch, // FDrawDispatchData + 計算ごとの中身（DrawDispatchData.h）。ここまでの描画を確定してから、計算シェーダーを順に実行する。
	BeginGpuTimestamp, // FGpuTimestampHandle。同じ描画先の GPU 区間の始点。
	EndGpuTimestamp, // FGpuTimestampHandle。対になる始点と同じ問い合わせの終点。
};

// Primitive3D の頂点のつなぎ方（DxLib の DX_PRIMTYPE_*）
enum class EDrawPrimitive : int32
{
	Points,         // 頂点 1 つが点 1 つ
	Lines,          // 2 つずつが線分 1 本（偶数個）
	LineStrip,      // 頂点を順につないだ折れ線
	Triangles,      // 3 つずつが三角形 1 つ（3 の倍数個）
	TriangleStrip,  // 直前の 2 つと新しい 1 つで三角形（帯。向きは、1 つおきに入れ替わって、全体で同じ向きになる）
	TriangleFan,    // 最初の頂点と、直前の 1 つと新しい 1 つで三角形（扇）
};

// Quad3D の向きの決め方
enum class EDrawQuadOrient : int32
{
	Camera,    // 実行のときのカメラの正面を向く（画面に平ら）。Angle は視線まわりの回転
	CameraY,   // Y 軸だけ回って、実行のときのカメラの方を向く（傾かない）
	Fixed,     // Right / Up の向きのまま
};

// 文字列の位置揃え（TextFont）。X が、左端 / 中央 / 右端になる
enum class EDrawTextAlign : uint8
{
	Left,
	Center,
	Right,
};

enum class EDrawBlend : int32
{
	Opaque,     // ブレンドしない（既定）
	Alpha,      // アルファブレンド（Param = 不透明度 0..255）
	Add,        // 加算
	Subtract,   // 減算
	Multiply,   // 乗算
	// 追加（既存の値は変えない）
	Invert,         // 描く色を反転する（DX_BLENDMODE_INVSRC）
	MultiplyAlpha,  // アルファ値を考慮した乗算（DX_BLENDMODE_MULA）
	PmaAlpha,       // 乗算済みアルファのアルファブレンド（DX_BLENDMODE_PMA_ALPHA）
	PmaAdd,         // 乗算済みアルファの加算（DX_BLENDMODE_PMA_ADD）
	PmaSubtract,    // 乗算済みアルファの減算（DX_BLENDMODE_PMA_SUB）
	PmaInvert,      // 乗算済みアルファの反転（DX_BLENDMODE_PMA_INVSRC）
	Custom,         // CustomBlend で決めたもの（FDrawContext::GetBlendMode が返すだけで、Blend には渡せない）
};

// カスタムブレンドの係数（DX_BLEND_*。Src = これから描く色、Dest = 描き先にある色。係数を掛けた結果を、EDrawBlendOp で組み合わせる）
enum class EDrawBlendFactor : int32
{
	Zero,           // 0
	One,            // 1
	SrcColor,       // Src の色
	InvSrcColor,    // 1 - Src の色
	SrcAlpha,       // Src のアルファ
	InvSrcAlpha,    // 1 - Src のアルファ
	DestColor,      // Dest の色
	InvDestColor,   // 1 - Dest の色
	DestAlpha,      // Dest のアルファ
	InvDestAlpha,   // 1 - Dest のアルファ
	SrcAlphaSat,    // min( Src のアルファ, 1 - Dest のアルファ )
};

// カスタムブレンドの組み合わせ方（DX_BLENDOP_*）
enum class EDrawBlendOp : int32
{
	Add,              // Src x 係数 + Dest x 係数
	Subtract,         // Src x 係数 - Dest x 係数
	ReverseSubtract,  // Dest x 係数 - Src x 係数
	Min,              // 小さいほう
	Max,              // 大きいほう
};

// アルファテストの比べ方（DX_CMP_*。描く色のアルファ値 と 基準値を比べて、成り立つ画素だけ描く）
enum class EDrawCompare : int32
{
	Never,          // 描かない
	Less,           // アルファ < 基準値
	Equal,          // アルファ == 基準値
	LessEqual,      // アルファ <= 基準値
	Greater,        // アルファ > 基準値
	NotEqual,       // アルファ != 基準値
	GreaterEqual,   // アルファ >= 基準値
	Always,         // 常に描く
};

// 3D のポリゴンの裏表の描き分け（DX_CULLING_*）。表 = 画面で頂点が時計回りに見える面（DxLib / Direct3D の向き。実測）
enum class EDrawCulling : int32
{
	None,         // 両面を描く
	BackFaces,    // 裏面（画面で反時計回りに見える面）を描かない（DX_CULLING_LEFT）
	FrontFaces,   // 表面（画面で時計回りに見える面）を描かない（DX_CULLING_RIGHT）
};

// 画像の外側（UV が 0..1 の外）の貼り方（DX_TEXADDRESS_*）
enum class EDrawTextureAddress : int32
{
	Wrap,     // 繰り返す
	Mirror,   // 折り返して、鏡のように繰り返す
	Clamp,    // 端の色を伸ばす
	Border,   // 外は描かない（透明な黒）
};

// フォグの濃さの決め方（DX_FOGMODE_*）
enum class EDrawFogMode : int32
{
	None,                 // フォグなし
	Exponential,          // 指数（密度に応じて、距離とともに濃くなる）
	ExponentialSquared,   // 指数の 2 乗（近くは薄く、あるところから急に濃くなる）
	Linear,               // 直線（Start で薄く始まり、End で最も濃くなる）
};

// ライトの種類（DX_LIGHTTYPE_*）
enum class EDrawLightType : int32
{
	Directional,   // 方向ライト（太陽のように、どこにあっても同じ向きから、同じ強さで照らす）
	Point,         // 点光源（電球のように、1 点から全方向へ。遠いほど暗い）
	Spot,          // スポットライト（懐中電灯のように、1 点から円錐の形に。遠いほど暗い）
};

// 画像を拡大・縮小・回転して描くときの、色の決め方（DX_DRAWMODE_*）
enum class EDrawFilter : int32
{
	Nearest,        // 一番近い画素の色（ギザギザ。既定）
	Bilinear,       // 周りの 4 画素をなめらかに混ぜる
	Anisotropic,    // 異方性フィルタリング（斜めから見たときも、なめらか）
};

// カスタムブレンドの設定（DxLib の SetDrawCustomBlendMode）。既定は、Src をそのまま描く（ブレンドしない）設定
struct FCustomBlend
{
	EDrawBlendFactor SrcColor = EDrawBlendFactor::One;
	EDrawBlendFactor DestColor = EDrawBlendFactor::Zero;
	EDrawBlendOp ColorOp = EDrawBlendOp::Add;
	EDrawBlendFactor SrcAlpha = EDrawBlendFactor::One;
	EDrawBlendFactor DestAlpha = EDrawBlendFactor::Zero;
	EDrawBlendOp AlphaOp = EDrawBlendOp::Add;
	// ブレンドのパラメータ（0..255。SrcAlpha を使う設定では、Src のアルファに掛かる）
	int32 Param = 255;
};

struct FDrawFlag
{
	static constexpr uint8 MeshIndex = 1 << 0; // SharedShaderMesh3D 専用。実行範囲の形状表を参照する。
	static constexpr uint8 Fill = 1 << 0;    // 塗りつぶし
	static constexpr uint8 FlipX = 1 << 1;   // 左右反転
	static constexpr uint8 FlipY = 1 << 2;   // 上下反転
	static constexpr uint8 AlignCenter = 1 << 3;   // TextFont: X が文字列の中央
	static constexpr uint8 AlignRight = 1 << 4;    // TextFont: X が文字列の右端
	static constexpr uint8 TwoSided = 1 << 5;      // Mesh3D: 裏も描く
	static constexpr uint8 UseRegularCulling = 1 << 6; // 材質mesh: 通常メッシュの裏面除去設定を使う
	static constexpr uint8 AntiAlias = 1 << 7;     // Triangle / Quad / Oval / RoundBox: なめらかに描く（座標を四捨五入しない）
};

//-----------------------------------------------------------------------------
// 種類ごとのデータ（すべてのメンバが 4 バイトの倍数で、隙間が無い。コマンドの並びを、ビット単位で比べられるように）
//-----------------------------------------------------------------------------
struct FDrawRgb
{
	uint8 R = 255;
	uint8 G = 255;
	uint8 B = 255;
	uint8 Unused = 0;
};

struct FDrawBoxData { int32 X0 = 0, Y0 = 0, X1 = 0, Y1 = 0; int32 Thickness = 1; FDrawRgb Color; };
struct FDrawCircleData { int32 X = 0, Y = 0, Radius = 0; int32 Thickness = 1; FDrawRgb Color; };
struct FDrawLineData { int32 X0 = 0, Y0 = 0, X1 = 0, Y1 = 0; int32 Thickness = 1; FDrawRgb Color; };
struct FDrawTextData { int32 X = 0, Y = 0; FDrawRgb Color; int32 Length = 0; /* 文字列が続く */ };
struct FDrawSpriteData { float32 X = 0.0f, Y = 0.0f, Scale = 1.0f, Angle = 0.0f; int32 Handle = -1; };
struct FDrawBlendData { int32 Mode = 0; int32 Param = 255; };

struct FDrawLine3DData { float32 P0[3] = {}, P1[3] = {}; FDrawRgb Color; };
struct FDrawTriangle3DData { float32 P0[3] = {}, P1[3] = {}, P2[3] = {}; FDrawRgb Color; };
struct FDrawSphere3DData { float32 Center[3] = {}; float32 Radius = 0.0f; int32 Div = 16; FDrawRgb Diffuse, Specular; };
struct FDrawCapsule3DData { float32 P0[3] = {}, P1[3] = {}; float32 Radius = 0.0f; int32 Div = 16; FDrawRgb Diffuse, Specular; };
struct FDrawCube3DData { float32 Min[3] = {}, Max[3] = {}; FDrawRgb Diffuse, Specular; };
struct FDrawBillboard3DData { float32 Pos[3] = {}; float32 Size = 1.0f; float32 Angle = 0.0f; int32 Handle = -1; };
// アフィン変換（DxLib の MATRIX の m[0..3][0..2]。最後の列は 0, 0, 0, 1 と決まっている）
struct FDrawMatrixData { float32 M[12] = {}; };
struct FDrawModelData { int32 Handle = -1; float32 M[12] = {}; int32 AnimIndex = -1; float32 AnimTime = 0.0f; };

// 画像 Handle の矩形 (SrcX, SrcY, SrcW, SrcH) を、矩形の中の点 (PivotX, PivotY)（矩形の左上が原点、ピクセル）が画面の (X, Y) に来るように描く。
// 反転（FlipX / FlipY）は、この基準点を軸にする（反転しても基準点は (X, Y) のまま）。回転も基準点まわり
struct FDrawSpriteRectData
{
	float32 X = 0.0f, Y = 0.0f;
	float32 ScaleX = 1.0f, ScaleY = 1.0f;
	float32 Angle = 0.0f;
	float32 PivotX = 0.0f, PivotY = 0.0f;
	int32 Handle = -1;
	int32 SrcX = 0, SrcY = 0, SrcW = 0, SrcH = 0;
};
struct FDrawBrightData { FDrawRgb Color; };
// Text と同じ並びの先頭に、フォントと縁取りの色を足したもの。文字列が続く
struct FDrawTextFontData { int32 X = 0, Y = 0; FDrawRgb Color; int32 Length = 0; int32 Font = -1; FDrawRgb EdgeColor; };
struct FDrawModelAnimData { int32 Handle = -1; int32 AttachIndex = -1; float32 Time = 0.0f; float32 Rate = 1.0f; };
// 付けたアニメーションの、指定した骨だけに適用する割合
struct FDrawModelAnimFrameData
{
	int32 Handle = -1;				// モデルの番号
	int32 AttachIndex = -1;		// 付けたアニメーションの番号
	int32 Frame = -1;				// 率を設定する骨の番号
	float32 Rate = 1.0f;			// この骨に適用する割合
	int32 bIncludeChildren = 1;	// 子の骨にも同じ割合を設定するか
};

struct FDrawRgba
{
	uint8 R = 255;
	uint8 G = 255;
	uint8 B = 255;
	uint8 A = 255;
};

// 画像 Handle の範囲 (U0, V0)-(U1, V1)（0..1。左上が 0, 0）を貼った、ワールドの四角形。大きさは Width x Height（ワールドの長さ）。
// (PivotX, PivotY)（画像の中の点。0..1、左上が 0, 0）が、Pos に来る。
// Orient が Fixed のとき、四角形の横は Right、縦（上）は Up（どちらも長さ 1）。Camera / CameraY のときは、実行のときのカメラから決めるので、Right / Up は使わない。
// 色 Color は、画像に掛かる色（A は不透明度）。両面が見える（背面のカリングはしない）。照明は、呼び出し側が決めたものに従う
struct FDrawQuad3DData
{
	float32 Pos[3] = {};
	float32 Right[3] = { 1.0f, 0.0f, 0.0f };
	float32 Up[3] = { 0.0f, 1.0f, 0.0f };
	float32 Width = 1.0f, Height = 1.0f;
	float32 PivotX = 0.5f, PivotY = 0.5f;
	float32 Angle = 0.0f;   // Camera のときの、視線まわりの回転（ラジアン）。正の向きは、オブジェクトを視線の軸まわりに正の Roll で回したときと同じ（右向きが上へ傾く）
	float32 U0 = 0.0f, V0 = 0.0f, U1 = 1.0f, V1 = 1.0f;
	int32 Handle = -1;
	int32 Orient = 0;       // EDrawQuadOrient
	FDrawRgba Color;
};


// 頂点バッファ VertexBuffer と、インデックスバッファ IndexBuffer（どちらも IAssetBackend が作ったもの）の、StartIndex から NumIndices 個のインデックス（3 の倍数）の三角形を描く。
// NumVertices は、使う頂点の数（頂点バッファの先頭から）。M はローカル -> ワールドの変換（アフィン変換。法線も、この行列で変わる）。
// Texture は画像のハンドル（負なら、画像なし）。色は、頂点の色（バッファに入っている）。前の状態（カリング）は、描いたあとに元に戻る（行列は、Execute の終わりで単位行列に戻る）
struct FDrawMeshData
{
	int32 VertexBuffer = -1;
	int32 IndexBuffer = -1;
	int32 NumVertices = 0;
	int32 StartIndex = 0;
	int32 NumIndices = 0;
	int32 Texture = -1;
	float32 M[12] = {};
};

// 2D の図形（座標は画面のピクセル、左上が原点）。Thickness は枠の太さ（塗りつぶしでは使わない。AntiAlias でない Triangle / Quad / RoundBox にも無い）。
// NumSegments は円・楕円・角の丸みを何角形で近似するか（0 なら、半径から決める。AntiAlias のときだけ使う）
struct FDrawPixelData { int32 X = 0, Y = 0; FDrawRgb Color; };
struct FDrawTriangleData { float32 X0 = 0.0f, Y0 = 0.0f, X1 = 0.0f, Y1 = 0.0f, X2 = 0.0f, Y2 = 0.0f; float32 Thickness = 1.0f; FDrawRgb Color; };
struct FDrawQuadData { float32 X0 = 0.0f, Y0 = 0.0f, X1 = 0.0f, Y1 = 0.0f, X2 = 0.0f, Y2 = 0.0f, X3 = 0.0f, Y3 = 0.0f; float32 Thickness = 1.0f; FDrawRgb Color; };
struct FDrawOvalData { float32 X = 0.0f, Y = 0.0f, Rx = 0.0f, Ry = 0.0f; float32 Thickness = 1.0f; int32 NumSegments = 0; FDrawRgb Color; };
struct FDrawRoundBoxData { float32 X0 = 0.0f, Y0 = 0.0f, X1 = 0.0f, Y1 = 0.0f, Rx = 0.0f, Ry = 0.0f; float32 Thickness = 1.0f; int32 NumSegments = 0; FDrawRgb Color; };
struct FDrawBoxAAData { float32 X0 = 0.0f, Y0 = 0.0f, X1 = 0.0f, Y1 = 0.0f; float32 Thickness = 1.0f; FDrawRgb Color; };
struct FDrawCircleAAData { float32 X = 0.0f, Y = 0.0f, Radius = 0.0f; float32 Thickness = 1.0f; int32 NumSegments = 0; FDrawRgb Color; };
struct FDrawLineAAData { float32 X0 = 0.0f, Y0 = 0.0f, X1 = 0.0f, Y1 = 0.0f; float32 Thickness = 1.0f; FDrawRgb Color; };

// 2D の画像の描画。Handle は画像のハンドル。座標はピクセル（左上が原点）。
// ImageQuad / ImagePartQuad の 4 つの角は、画像の 左上・右上・右下・左下 が行く先（DrawModiGraph と同じ順）
struct FDrawImageData { float32 X = 0.0f, Y = 0.0f; int32 Handle = -1; };
struct FDrawImageStretchData { float32 X0 = 0.0f, Y0 = 0.0f, X1 = 0.0f, Y1 = 0.0f; int32 Handle = -1; };
struct FDrawImageQuadData { float32 X[4] = {}, Y[4] = {}; int32 Handle = -1; };
struct FDrawImagePartData { float32 X = 0.0f, Y = 0.0f; int32 SrcX = 0, SrcY = 0, SrcW = 0, SrcH = 0; int32 Handle = -1; };
struct FDrawImagePartStretchData { float32 X0 = 0.0f, Y0 = 0.0f, X1 = 0.0f, Y1 = 0.0f; int32 SrcX = 0, SrcY = 0, SrcW = 0, SrcH = 0; int32 Handle = -1; };
struct FDrawImagePartQuadData { float32 X[4] = {}, Y[4] = {}; int32 SrcX = 0, SrcY = 0, SrcW = 0, SrcH = 0; int32 Handle = -1; };
// 画像の中の点 (PivotX, PivotY)（左上が原点、ピクセル）が画面の (X, Y) に来る。拡大・回転・反転は、その点を軸にする（反転しても、その点は (X, Y) のまま）
struct FDrawSpritePivotData { float32 X = 0.0f, Y = 0.0f, PivotX = 0.0f, PivotY = 0.0f, ScaleX = 1.0f, ScaleY = 1.0f, Angle = 0.0f; int32 Handle = -1; };
// 矩形 (X0, Y0)-(X1, Y1) を、画像の繰り返しで埋める。OffsetX / OffsetY はタイルの並びのずれ（ピクセル）、Scale は画像の拡大率、Angle は画像の回転（ラジアン）
struct FDrawTileData { int32 X0 = 0, Y0 = 0, X1 = 0, Y1 = 0, OffsetX = 0, OffsetY = 0; float32 Scale = 1.0f, Angle = 0.0f; int32 Handle = -1; };
// 円グラフのように、画像を、真上から時計回りに Percent（0..100）まで描く。(X, Y) は画像の中心。StartPercent（0..100）は描き始める位置
struct FDrawCircleGaugeData { float32 X = 0.0f, Y = 0.0f, Percent = 100.0f, StartPercent = 0.0f, Scale = 1.0f; int32 Handle = -1; };

// 描画状態。値は、EDrawBlendFactor / EDrawBlendOp / EDrawCompare / EDrawFilter の数値
struct FDrawCustomBlendData { int32 SrcColor = 1, DestColor = 0, ColorOp = 0, SrcAlpha = 1, DestAlpha = 0, AlphaOp = 0, Param = 255; };
struct FDrawAddColorData { int32 R = 0, G = 0, B = 0; };
// Enabled が 0 なら、アルファテストをしない（Mode・Reference は使わない）
struct FDrawAlphaTestData { int32 Enabled = 0, Mode = 0, Reference = 0; };
struct FDrawFilterData { int32 Mode = 0; };
// クリップ範囲 (X0, Y0)-(X1, Y1)。右と下の端は含まない
struct FDrawClipData { int32 X0 = 0, Y0 = 0, X1 = 0, Y1 = 0; };
// PopClip は中身を持たない（命令の大きさを 4 バイトの倍数にするため、1 ワードだけ持つ）
struct FDrawPopClipData { int32 Unused = 0; };
// 描画先。Handle は、描画先にできる画像（CRenderTarget）のハンドル
struct FDrawTargetData { int32 Handle = -1; };

// 一つの描画先内でだけ使うブルーム。命令の全バイトを検査できるよう真偽値も 1 ワードで渡す。
struct FDrawTargetWithBloomData
{
	static constexpr uint8 Flag = 2; // PushTarget のブルーム指定。
	int32 Handle = -1; // 専用深度を持つ色画像の番号。
	int32 bEnabled = 0; // 1 ならブルームを適用する。
	float32 Intensity = 0.0f; // 足し戻す光の倍率。
	float32 Threshold = 0.0f; // 抽出を始める線形輝度。
};

// 描画先ごとの露出と任意のブルーム。列挙値は未使用のバイトが生じないよう 1 ワードで渡す。
struct FDrawTargetWithExposureData
{
	static constexpr uint8 Flag = 4; // ブルームを同時に指定する場合はその印も付ける。
	static constexpr uint8 MaskFlag = 8; // 白以外のときだけ、このデータの直後に測光マスクが続く。
	FDrawTargetWithBloomData Target; // 色の描画先と、同時に指定した場合のブルーム。
	uint32 ViewId = 0; // 同じ画像を使う視点を区別する。
	uint32 Mode = 0; // 固定か自動かを表す ESceneExposureMode の値。
	float32 Ev = 0.0f; // HDR の露出補正。
	float32 AutoMinEv = 0.0f; // 自動で選ぶ段数の下限。
	float32 AutoMaxEv = 0.0f; // 自動で選ぶ段数の上限。
	float32 AutoKey = 0.0f; // 目標の明るさ。
	float32 AutoSpeed = 0.0f; // 明るさの変化に追従する速さ。
	float32 AutoLowPercent = 10.0f; // 暗い側から数えた測光範囲の下限。
	float32 AutoHighPercent = 90.0f; // 暗い側から数えた測光範囲の上限。
	float32 AutoSpeedUp = -1.0f; // 暗所から明所への順応速度。−1 なら共通値。
	float32 AutoSpeedDown = -1.0f; // 明所から暗所への順応速度。−1 なら共通値。
};

// 色の描画先と、既存の別の描画先が所有する深度を組み合わせる。
struct FDrawTargetWithDepthData
{
	static constexpr uint8 Flag = 1; // PushTarget に二つのハンドルを載せる印。
	int32 Handle = -1; // 色を書き込む画像。
	int32 DepthOwner = -1; // 深度を所有する描画先。通常の PushTarget では未指定。
	uint32 ClearRgba = 0; // 色を初期化するときの 0xRRGGBBAA。
	int32 bClearColor = 0; // 色だけを初期化する指定。深度は常に保持する。
};
// PopTarget は中身を持たない（命令の大きさを 4 バイトの倍数にするため、1 ワードだけ持つ）
struct FDrawPopTargetData { int32 Unused = 0; };
// 描画先を塗りつぶす色（各 0..255）
struct FDrawClearData { int32 R = 0, G = 0, B = 0, A = 0; };
// いまの描画先の矩形 (X0, Y0)-(X1, Y1)（右と下の端は含まない）を、画像 Handle へ写す
struct FDrawCopyScreenData { int32 X0 = 0, Y0 = 0, X1 = 0, Y1 = 0; int32 Handle = -1; };

// 画像のフィルターの種類（GraphFilter の DX_GRAPH_FILTER_*。既存の値は変えない）
enum class EDrawGraphFilter : int32
{
	Mono,             // 単色化（青色差・赤色差でずらせる）
	Gauss,            // ぼかし
	DownScale,        // 縮小（変換先は、元の 1 / Divisor の大きさ）
	BrightClip,       // 明るさでクリップ
	BrightScale,      // 指定の明るさの範囲を、全体に広げる
	Hsb,              // 色相・彩度・明るさ
	Invert,           // 階調の反転
	Level,            // レベル補正
	TwoColor,         // 2 階調化
	GradientMap,      // グラデーションマップ
	Replacement,      // 色の置換
	PremulAlpha,      // 乗算されていないアルファの画像を、乗算済みアルファにする
	InterpAlpha,      // 乗算済みアルファの画像を、乗算されていないアルファにする
	BicubicScale,     // バイキュービックで、指定の大きさへ拡大・縮小
	Lanczos3Scale,    // Lanczos-3 で、指定の大きさへ拡大・縮小
	FloatColorScale,  // 色の成分ごとに、引いてから掛ける
};

// 2 枚の画像の混ぜ方（GraphBlend の DX_GRAPH_BLEND_*。既存の値は変えない）
enum class EDrawGraphBlend : int32
{
	Normal,             // 通常（混ぜる画像のアルファで混ざる。出力のアルファは元の画像のもの）
	RgbaSelectMix,      // 出力の R / G / B / A を、2 枚の画像の成分から選ぶ（EDrawRgbaSelect）
	Multiply,           // 乗算
	Difference,         // 減算
	Add,                // 加算
	Screen,             // スクリーン
	Overlay,            // オーバーレイ
	Dodge,              // 覆い焼き
	Burn,               // 焼き込み
	Darken,             // 比較（暗）
	Lighten,            // 比較（明）
	SoftLight,          // ソフトライト
	HardLight,          // ハードライト
	Exclusion,          // 除外
	NormalAlphaCh,      // アルファつきの画像どうしの通常合成（アルファも重なる）
	AddAlphaCh,         // アルファつきの画像どうしの加算合成
	MultiplyAlphaOnly,  // アルファチャンネルだけの乗算
	Mask,               // マスク（元の画像に、混ぜる画像を通常に描いて、元の画像のアルファを優先する）
};

// RgbaSelectMix で、出力の成分に選ぶもの（DX_RGBA_SELECT_*。Src = 元の画像、Blend = 混ぜる画像、Inv = 反転）
enum class EDrawRgbaSelect : int32
{
	SrcR, SrcG, SrcB, SrcA,
	BlendR, BlendG, BlendB, BlendA,
	SrcInvR, SrcInvG, SrcInvB, SrcInvA,
	BlendInvR, BlendInvG, BlendInvB, BlendInvA,
};

// マスクの画像の、どの成分をマスクの値にするか（DX_MASKGRAPH_CH_*）
enum class EDrawMaskChannel : int32
{
	Alpha,
	Red,
	Green,
	Blue,
};

// 画像のフィルター。Source を Dest へ掛ける（Source と Dest が同じで HasRect が 0 なら、その場で。矩形があれば、Source の矩形を、Dest の (DestX, DestY) へ）。
// Params は、種類ごとの引数（FGraphFilter を参照。float は、ビットのまま入れる）。Map はグラデーションマップの画像。
// Blend が 1 なら、結果を、転送先に、アルファブレンドで重ねる（0 なら、置き換える）。Premultiplied が 1 なら、乗算済みアルファの画像用の版
struct FDrawImageFilterData
{
	int32 Source = -1, Dest = -1;
	int32 Type = 0;
	int32 Premultiplied = 0;
	int32 Blend = 0;
	int32 HasRect = 0;
	int32 SrcX = 0, SrcY = 0, SrcW = 0, SrcH = 0, DestX = 0, DestY = 0;
	int32 Map = -1;
	int32 Params[8] = {};
};

// 2 枚の画像を混ぜて Dest へ出す。Ratio は混ぜる強さ（0..255）。Select は、RgbaSelectMix の出力の R / G / B / A（EDrawRgbaSelect）
struct FDrawImageBlendData
{
	int32 Base = -1, Blend = -1, Dest = -1;
	int32 Type = 0;
	int32 Ratio = 255;
	int32 Premultiplied = 0;
	int32 Select[4] = { 0, 1, 2, 3 };
};

// マスク。Handle は、アルファを持つ描画先（CRenderTarget）のハンドル。Channel は EDrawMaskChannel。
// Invert が 0 なら、マスクの値が大きいところほど濃く描かれる（0 で描かれず、255 でそのまま）。1 なら逆（0 でそのまま）。マスクの画像の外は、値が 255 として扱われる
struct FDrawMaskData { int32 Handle = -1; int32 Channel = 0; int32 Invert = 0; };
// PopMask は中身を持たない（命令の大きさを 4 バイトの倍数にするため、1 ワードだけ持つ）
struct FDrawPopMaskData { int32 Unused = 0; };
// カメラ（FCamera の値。Orthographic が 0 なら透視射影、1 なら正射影）
struct FDrawCameraData
{
	float32 Position[3] = {};
	float32 Target[3] = {};
	float32 Up[3] = {};
	int32 Orthographic = 0;
	float32 FovY = 0.0f;
	float32 OrthoHeight = 0.0f;
	float32 Near = 0.0f;
	float32 Far = 0.0f;
	float32 HorizontalStretch = 1.0f;
	float32 ScreenOffsetX = 0.0f;
	float32 ScreenOffsetY = 0.0f;
};
// PopCamera は中身を持たない（命令の大きさを 4 バイトの倍数にするため、1 ワードだけ持つ）
struct FDrawPopCameraData { int32 Unused = 0; };

// 3D の描画状態。列挙の値は、EDrawCompare / EDrawCulling / EDrawTextureAddress / EDrawFogMode の数値
// 深度バッファ: TestDepth が 1 なら比べる、WriteDepth が 1 なら書く。Compare は描く物の深度と深度バッファの値の比べ方、Bias は書く深度に足す偏り
struct FDrawDepthData { int32 TestDepth = 1, WriteDepth = 1, Compare = 3, Bias = 0; };
struct FDrawCullingData { int32 Mode = 0; };
struct FDrawTextureAddressData { int32 U = 0, V = 0; };
// Enabled が 0 なら、変換しない（ほかの値は使わない）
struct FDrawTextureTransformData
{
	int32 Enabled = 0;
	float32 TranslationU = 0.0f, TranslationV = 0.0f;
	float32 ScaleU = 1.0f, ScaleV = 1.0f;
	float32 CenterU = 0.0f, CenterV = 0.0f;
	float32 Rotation = 0.0f;
};
// フォグ（Fog と HeightFog で共通）。Mode が 0（None）なら、フォグをやめる（ほかの値は使わない）。Start / End は、Fog なら視点からの奥行き、HeightFog なら高さ
struct FDrawFogData
{
	int32 Mode = 0;
	FDrawRgb Color;
	float32 Start = 0.0f, End = 1.0f, Density = 0.0f;
};
struct FDrawAnisotropyData { int32 Level = 1; };
// ClearDepth は中身を持たない（命令の大きさを 4 バイトの倍数にするため、1 ワードだけ持つ）
struct FDrawClearDepthData { int32 Unused = 0; };
// PopWorldMatrix は中身を持たない（命令の大きさを 4 バイトの倍数にするため、1 ワードだけ持つ）
struct FDrawPopWorldMatrixData { int32 Unused = 0; };

// シャドウマップ（影の絵）の定数
namespace NDrawShadowMap
{
	// 同時に影を受けられるシャドウマップの数（DxLib の SetUseShadowMap のスロット 0〜2）
	constexpr int32 NumSlots = 3;

	// スロットのビット（スロット 0 が 1、1 が 2、2 が 4）。ライトが、どのスロットの影を受けるかの指定（ビットの和）に使う
	constexpr int32 SlotBit( int32 Slot ) { return 1 << Slot; }

	// すべてのスロットの影を受ける（DxLib の既定）
	constexpr int32 AllSlots = 7;

	// シャドウマップの縦横の大きさの上限（DxLib がこれを超えると作れない）
	constexpr int32 MaxSize = 16384;
}

// シェーダーの定数
namespace NDrawShader
{
	// シェーダーが読める画像の段の数（t0〜t15。DxLib の SetUseTextureToShader の段 0〜15）
	constexpr int32 NumTextureStages = 16;

	// 定数バッファのスロットのうち、使えるもの（HLSL の register( bN ) の N）。0〜3 は DxLib 自身が使い、上書きすると普通の 3D の描画が壊れる（実測）。14 以上は D3D11 の上限を超える
	constexpr int32 FirstUserSlot = 4;
	constexpr int32 LastUserSlot = 13;

	// 1 つの定数バッファの大きさの上限（バイト。16 の倍数であること。4x4 の行列 64 個）
	constexpr int32 MaxConstantBytes = 4096;

	// ピクセルシェーダーの出力（SV_TargetN）の数（0〜7。0 は、いまの描画先）。ShaderOutputTarget で決められるのは 1〜7
	constexpr int32 NumOutputTargets = 8;
}

// ライティング（光）。色は float（0..1 を超えてもよい）。Type は EDrawLightType の数値
// UseLighting: Enabled が 0 なら、光の計算をしない（図形の色がそのまま出る）。DefaultLight: DxLib に最初からある 1 つのライトの入り切り
struct FDrawUseLightingData { int32 Enabled = 1; };
// ShadowMapSlots: このライトが影を受けるスロットのビットの和（NDrawShadowMap::SlotBit）。既定は全部
struct FDrawDefaultLightData { int32 Enabled = 1; int32 ShadowMapSlots = NDrawShadowMap::AllSlots; };
struct FDrawAmbientLightData { float32 Color[3] = {}; };
// 面の材質。UseVertexDiffuse が 1 なら、拡散光の色は、図形（頂点）に付けた色で、Diffuse は使われない（0 なら Diffuse だけ）。UseVertexSpecular も同じ（Specular）。
// 既定値は、DxLib の既定の材質（実測）
struct FDrawSurfaceMaterialData
{
	float32 Diffuse[3] = { 0.8f, 0.8f, 0.8f };
	float32 Ambient[3] = {};
	float32 Specular[3] = { 0.8f, 0.8f, 0.8f };
	float32 Emissive[3] = {};
	float32 Shininess = 20.0f;
	int32 UseVertexDiffuse = 1;
	int32 UseVertexSpecular = 1;
};
// 光の計算の仕方。IgnoreSurfaceAngle が 1 なら、面の向きと光の角度に関係なく、全力で照らす（SetUseLightAngleAttenuation( FALSE )）
struct FDrawLightingOptionsData { int32 UseSpecular = 1, PixelLighting = 0, WrapLighting = 0, IgnoreSurfaceAngle = 0; };
// ライト 1 つ。Position は Point / Spot、Direction は Directional / Spot で使う
struct FDrawLightData
{
	int32 Type = 0;
	float32 Position[3] = {};
	float32 Direction[3] = { 0.0f, -1.0f, 0.0f };
	float32 Diffuse[3] = { 1.0f, 1.0f, 1.0f };
	float32 Specular[3] = { 1.0f, 1.0f, 1.0f };
	float32 Ambient[3] = {};
	float32 Range = 1000.0f;
	float32 ConstantAttenuation = 1.0f, LinearAttenuation = 0.0f, QuadraticAttenuation = 0.0f;
	float32 OuterAngle = 1.0f, InnerAngle = 0.5f;
	// このライトが影を受けるスロットのビットの和（NDrawShadowMap::SlotBit）。既定は全部
	int32 ShadowMapSlots = NDrawShadowMap::AllSlots;
};
// PopLight は中身を持たない（命令の大きさを 4 バイトの倍数にするため、1 ワードだけ持つ）
struct FDrawPopLightData { int32 Unused = 0; };

// 3D 図形の追加
struct FDrawPixel3DData { float32 Pos[3] = {}; FDrawRgb Color; };
struct FDrawCone3DData { float32 Top[3] = {}, Bottom[3] = {}; float32 Radius = 0.0f; int32 Div = 16; FDrawRgb Diffuse, Specular; };
// 画像 Handle を、カメラの方へ向けて置く（DrawBillboard3D）。Size は画像の横の長さ（ワールド）で、縦は画像の縦横比で決まる。
// 画像の中の点 (PivotX, PivotY)（0..1、左上が 0, 0。範囲の外でもよい）が Pos に来て、Angle（ラジアン。正は反時計回り）の回転も、この点を中心にする
struct FDrawBillboardPivot3DData { float32 Pos[3] = {}; float32 Size = 1.0f; float32 PivotX = 0.5f, PivotY = 0.5f; float32 Angle = 0.0f; int32 Handle = -1; };
// 画像 Handle の 左上・右上・右下・左下 を、Pos から (X, Y) だけずれた点へ動かす（DrawModiBillboard3D）。ずれはワールドの長さで、カメラから見て、右が +X、上が +Y。Corner = X0, Y0, X1, Y1, X2, Y2, X3, Y3
struct FDrawBillboardQuad3DData { float32 Pos[3] = {}; float32 Corner[8] = {}; int32 Handle = -1; };
// 画像の中心を Pos に置き、カメラの方へ向ける（DrawRotaGraph3D / DrawExtendGraph3D）。大きさは、画像の 1 ピクセルがワールドの Scale の長さ
struct FDrawSprite3DData { float32 Pos[3] = {}; float32 Scale = 1.0f; float32 Angle = 0.0f; int32 Handle = -1; };
struct FDrawSpriteStretch3DData { float32 Pos[3] = {}; float32 ScaleX = 1.0f, ScaleY = 1.0f; int32 Handle = -1; };
// 画像の中の点 (PivotX, PivotY)（ピクセル。左上が 0, 0）が Pos に来る（DrawRota2Graph3D）。回転と反転の中心は、画像の中心でなく、この点
struct FDrawSpritePivot3DData { float32 Pos[3] = {}; float32 PivotX = 0.0f, PivotY = 0.0f; float32 ScaleX = 1.0f, ScaleY = 1.0f; float32 Angle = 0.0f; int32 Handle = -1; };

// 頂点の並びを、点・線・三角形として描く（DrawPrimitive3D / DrawPrimitiveIndexed3D）。後ろに、頂点 NumVertices 個（FDrawVertex3D）、続けてインデックス NumIndices 個（uint16。2 個で 1 ワード。奇数個なら 0 で埋める）が続く。
// NumIndices が 0 なら、頂点を順に使う。0 より大きければ、インデックスの順に頂点を使う。Texture が負なら、画像なし
struct FDrawPrimitive3DData
{
	int32 Type = 0;   // EDrawPrimitive
	int32 Texture = -1;
	int32 NumVertices = 0;
	int32 NumIndices = 0;

	// 命令全体のワード数（ヘッダー 1 + 固定部分 + 頂点 + インデックス）。引数が負のときは 0
	static constexpr size_t GetCommandWords( int32 InNumVertices, int32 InNumIndices )
	{
		return InNumVertices < 0 || InNumIndices < 0 ? 0
			: 1 + sizeof( FDrawPrimitive3DData ) / 4 + static_cast<size_t>( InNumVertices ) * ( sizeof( FDrawVertex3D ) / 4 ) + ( static_cast<size_t>( InNumIndices ) + 1 ) / 2;
	}
};

// 拡大・回転・縦書きができる文字列。(X, Y) に、文字列の中の基準点（AnchorX, AnchorY: 文字列の大きさに対する割合。横書きは左上が 0, 0、縦書きは右上が 0, 0 で AnchorX は左へ増える）が来る。
// 拡大と回転は、基準点を中心にする。Angle はラジアン（正の向きは時計回り）。Font が負なら、既定のフォント。Vertical が 1 なら縦書き。
// 文字列（'\0' 終端、4 バイト境界まで 0 で埋める）が続く。Length は、終端を除く長さ（バイト）
struct FDrawTextStyledData
{
	float32 X = 0.0f, Y = 0.0f;
	float32 ScaleX = 1.0f, ScaleY = 1.0f;
	float32 Angle = 0.0f;
	float32 AnchorX = 0.0f, AnchorY = 0.0f;
	FDrawRgb Color;
	FDrawRgb EdgeColor;
	int32 Font = -1;
	int32 Length = 0;
	int32 Vertical = 0;
};

// 頂点バッファ（と、あればインデックスバッファ）の一部を描く。バッファの大きさ（NumBufferVertices / NumBufferIndices）は、記録のときに決めた値（バッファの大きさは変わらない）。
// IndexBuffer が負なら、インデックスなし: 頂点バッファの Start から Num 個を順に使う（BaseVertex は 0）。0 以上なら、インデックスあり: インデックスバッファの Start から Num 個のインデックスで頂点を選び、各インデックスに BaseVertex を足す。Texture が負なら、画像なし
struct FDrawPrimitiveBuffer3DData
{
	int32 Type = 0;   // EDrawPrimitive
	int32 Texture = -1;
	int32 VertexBuffer = -1;
	int32 NumBufferVertices = 0;
	int32 IndexBuffer = -1;
	int32 NumBufferIndices = 0;
	int32 Start = 0;
	int32 Num = 0;
	int32 BaseVertex = 0;
};

// シャドウマップへの描画を始める。Handle が負（記録のときに使えなかった）なら、対の EndShadowMap まで、描く命令を飛ばす（影を落とすはずの図形が、画面にそのまま描かれないように）。
// Direction は光が進む向き（長さは問わない）。HasArea が 0 なら、影の範囲は、始めるときのカメラの視錐台に自動で合わせる。そうでなければ、AreaMin〜AreaMax（ワールドの箱）。
// AdjustDepth は、影の判定に足す深さの補正（正規化した深度。小さすぎると面が自分の影で縞になり、大きすぎると影が出ない）
struct FDrawBeginShadowMapData
{
	int32 Handle = -1;
	float32 Direction[3] = { 0.0f, -1.0f, 0.0f };
	int32 HasArea = 0;
	float32 AreaMin[3] = {};
	float32 AreaMax[3] = {};
	float32 AdjustDepth = 0.005f;
};
// EndShadowMap は中身を持たない（命令の大きさを 4 バイトの倍数にするため、1 ワードだけ持つ）
struct FDrawEndShadowMapData { int32 Unused = 0; };
// スロット Slot（0〜2）に、シャドウマップ Handle を使わせる。Handle が負なら、そのスロットを使わない
struct FDrawUseShadowMapData { int32 Slot = 0; int32 Handle = -1; };
// シャドウマップの中身（深度）を、画面の矩形 (X0, Y0)〜(X1, Y1) に描く（確かめる用）
struct FDrawPreviewShadowMapData { int32 Handle = -1; int32 X0 = 0, Y0 = 0, X1 = 0, Y1 = 0; };

// 頂点シェーダー（Stage が 0）か、ピクセルシェーダー（Stage が 1）を、使わせる。Handle が負なら、その種類のシェーダーを使わない
struct FDrawUseShaderData { int32 Stage = 0; int32 Handle = -1; };
// 定数バッファの中身を NumBytes バイト（NDrawShader::MaxConstantBytes 以下の、16 の倍数）にして、Stage 側のスロット Slot（NDrawShader::FirstUserSlot〜LastUserSlot）に置く。
// 後ろに、中身が NumBytes / 4 ワード続く
struct FDrawShaderConstantsData { int32 Stage = 0; int32 Slot = NDrawShader::FirstUserSlot; int32 NumBytes = 0; };
// シェーダーの段 Stage（0〜15）に、画像 Handle を置く。Handle が負なら、その段を空にする
struct FDrawShaderTextureData
{
	static constexpr uint8 DepthFlag = 1; // 色画像番号から、同じ描画先の専用深度を解決する。
	int32 Stage = 0; // シェーダーの画像番号。
	int32 Handle = -1; // 描画先または画像の番号。負なら解除する。
};
// ピクセルシェーダーの出力 Index（1〜7。SV_TargetN の N）を、描画先 Handle に書く。Handle が負なら、その出力を書かない
struct FDrawShaderOutputTargetData { int32 Index = 1; int32 Handle = -1; };

// シェーダーに渡す 3D の頂点 1 つ（DxLib の VERTEX3DSHADER。88 バイト）。色は R, G, B, A。
// 頂点シェーダーの入力は、この並びのとおりに、先頭から飛ばさずに宣言する（DxLib は、宣言した順に詰めて読む）
struct FDrawShaderVertex3D
{
	float32 Position[3] = {};
	float32 SubPosition[4] = {};
	float32 Normal[3] = { 0.0f, 1.0f, 0.0f };
	float32 Tangent[3] = { 1.0f, 0.0f, 0.0f };
	float32 Binormal[3] = { 0.0f, 0.0f, 1.0f };
	uint8 Diffuse[4] = { 255, 255, 255, 255 };
	uint8 Specular[4] = { 0, 0, 0, 0 };
	float32 U = 0.0f, V = 0.0f;
	float32 SubU = 0.0f, SubV = 0.0f;
};

// シェーダーで、3D の頂点の並びを描く。後ろに、頂点 NumVertices 個（FDrawShaderVertex3D）、続けてインデックス NumIndices 個（uint16。2 個で 1 ワード。奇数個なら 0 で埋める）が続く。
// NumIndices が 0 なら、頂点を順に使う。0 より大きければ、インデックスの順に頂点を使う。Type は EDrawPrimitive
struct FDrawPrimitiveShader3DData
{
	int32 Type = 0;
	int32 NumVertices = 0;
	int32 NumIndices = 0;
	int32 Reserved = 0;

	// 命令全体のワード数（ヘッダー 1 + 固定部分 + 頂点 + インデックス）。引数が負のときは 0
	static constexpr size_t GetCommandWords( int32 InNumVertices, int32 InNumIndices )
	{
		return InNumVertices < 0 || InNumIndices < 0 ? 0
			: 1 + sizeof( FDrawPrimitiveShader3DData ) / 4 + static_cast<size_t>( InNumVertices ) * ( sizeof( FDrawShaderVertex3D ) / 4 ) + ( static_cast<size_t>( InNumIndices ) + 1 ) / 2;
	}
};

// 画面の矩形を、利用者のピクセルシェーダーで描く。位置と大きさは、描画先の画素の座標（左上が 0, 0）。実行のときに、いまの描画先の大きさでクリップ座標に直す。
// 画像の座標は、矩形の左上が (U0, V0)、右下が (U1, V1)。Color は頂点の色（R, G, B, A）
// 組み込みの頂点シェーダーが、ピクセルシェーダーに渡すもの: float4 Position : SV_POSITION、float4 Color : COLOR0、float2 Uv : TEXCOORD0、float4 Extra : TEXCOORD1（ShaderRect では 0。使わなければ、宣言しなくてよい）
struct FDrawShaderRectData
{
	float32 X = 0.0f, Y = 0.0f;
	float32 Width = 0.0f, Height = 0.0f;
	float32 U0 = 0.0f, V0 = 0.0f;
	float32 U1 = 1.0f, V1 = 1.0f;
	uint8 Color[4] = { 255, 255, 255, 255 };
};

// ワールドの四角形（Quad。向きの決め方と各項目は FDrawQuad3DData。Handle は使わない）を、利用者のピクセルシェーダーで描く。
// Extra は、四角形ごとに渡す 4 つの数（ピクセルシェーダーの float4 Extra : TEXCOORD1。粒子の寿命の位置などに使う）
struct FDrawShaderQuad3DData
{
	FDrawQuad3DData Quad;
	float32 Extra[4] = {};
};

#define DRAW_DATA_CHECK( Type ) \
	static_assert( sizeof( Type ) % 4 == 0 && bIsTriviallyCopyable<Type>, #Type " must be made of 4-byte words with no padding" )
DRAW_DATA_CHECK( FDrawBoxData );
DRAW_DATA_CHECK( FDrawCircleData );
DRAW_DATA_CHECK( FDrawLineData );
DRAW_DATA_CHECK( FDrawTextData );
DRAW_DATA_CHECK( FDrawSpriteData );
DRAW_DATA_CHECK( FDrawBlendData );
DRAW_DATA_CHECK( FDrawLine3DData );
DRAW_DATA_CHECK( FDrawTriangle3DData );
DRAW_DATA_CHECK( FDrawSphere3DData );
DRAW_DATA_CHECK( FDrawCapsule3DData );
DRAW_DATA_CHECK( FDrawCube3DData );
DRAW_DATA_CHECK( FDrawBillboard3DData );
DRAW_DATA_CHECK( FDrawMatrixData );
DRAW_DATA_CHECK( FDrawModelData );
DRAW_DATA_CHECK( FDrawSpriteRectData );
DRAW_DATA_CHECK( FDrawBrightData );
DRAW_DATA_CHECK( FDrawTextFontData );
DRAW_DATA_CHECK( FDrawModelAnimData );
DRAW_DATA_CHECK( FDrawModelAnimFrameData );
DRAW_DATA_CHECK( FDrawQuad3DData );
DRAW_DATA_CHECK( FDrawMeshData );
DRAW_DATA_CHECK( FDrawPixelData );
DRAW_DATA_CHECK( FDrawTriangleData );
DRAW_DATA_CHECK( FDrawQuadData );
DRAW_DATA_CHECK( FDrawOvalData );
DRAW_DATA_CHECK( FDrawRoundBoxData );
DRAW_DATA_CHECK( FDrawBoxAAData );
DRAW_DATA_CHECK( FDrawCircleAAData );
DRAW_DATA_CHECK( FDrawLineAAData );
DRAW_DATA_CHECK( FDrawImageData );
DRAW_DATA_CHECK( FDrawImageStretchData );
DRAW_DATA_CHECK( FDrawImageQuadData );
DRAW_DATA_CHECK( FDrawImagePartData );
DRAW_DATA_CHECK( FDrawImagePartStretchData );
DRAW_DATA_CHECK( FDrawImagePartQuadData );
DRAW_DATA_CHECK( FDrawSpritePivotData );
DRAW_DATA_CHECK( FDrawTileData );
DRAW_DATA_CHECK( FDrawCircleGaugeData );
DRAW_DATA_CHECK( FDrawCustomBlendData );
DRAW_DATA_CHECK( FDrawAddColorData );
DRAW_DATA_CHECK( FDrawAlphaTestData );
DRAW_DATA_CHECK( FDrawFilterData );
DRAW_DATA_CHECK( FDrawClipData );
DRAW_DATA_CHECK( FDrawPopClipData );
DRAW_DATA_CHECK( FDrawTargetData );
DRAW_DATA_CHECK( FDrawTargetWithBloomData );
DRAW_DATA_CHECK( FDrawTargetWithExposureData );
DRAW_DATA_CHECK( FDrawTargetWithDepthData );
DRAW_DATA_CHECK( FDrawPopTargetData );
DRAW_DATA_CHECK( FDrawClearData );
DRAW_DATA_CHECK( FDrawCopyScreenData );
DRAW_DATA_CHECK( FDrawImageFilterData );
DRAW_DATA_CHECK( FDrawImageBlendData );
DRAW_DATA_CHECK( FDrawMaskData );
DRAW_DATA_CHECK( FDrawPopMaskData );
DRAW_DATA_CHECK( FDrawCameraData );
DRAW_DATA_CHECK( FDrawPopCameraData );
DRAW_DATA_CHECK( FDrawTextStyledData );
DRAW_DATA_CHECK( FDrawDepthData );
DRAW_DATA_CHECK( FDrawCullingData );
DRAW_DATA_CHECK( FDrawTextureAddressData );
DRAW_DATA_CHECK( FDrawTextureTransformData );
DRAW_DATA_CHECK( FDrawFogData );
DRAW_DATA_CHECK( FDrawAnisotropyData );
DRAW_DATA_CHECK( FDrawClearDepthData );
DRAW_DATA_CHECK( FDrawPopWorldMatrixData );
DRAW_DATA_CHECK( FDrawUseLightingData );
DRAW_DATA_CHECK( FDrawDefaultLightData );
DRAW_DATA_CHECK( FDrawAmbientLightData );
DRAW_DATA_CHECK( FDrawSurfaceMaterialData );
DRAW_DATA_CHECK( FDrawLightingOptionsData );
DRAW_DATA_CHECK( FDrawLightData );
DRAW_DATA_CHECK( FDrawPopLightData );
DRAW_DATA_CHECK( FDrawPixel3DData );
DRAW_DATA_CHECK( FDrawCone3DData );
DRAW_DATA_CHECK( FDrawBillboardPivot3DData );
DRAW_DATA_CHECK( FDrawBillboardQuad3DData );
DRAW_DATA_CHECK( FDrawSprite3DData );
DRAW_DATA_CHECK( FDrawSpriteStretch3DData );
DRAW_DATA_CHECK( FDrawSpritePivot3DData );
DRAW_DATA_CHECK( FDrawVertex3D );
DRAW_DATA_CHECK( FDrawPrimitive3DData );
DRAW_DATA_CHECK( FDrawPrimitiveBuffer3DData );
DRAW_DATA_CHECK( FDrawBeginShadowMapData );
DRAW_DATA_CHECK( FDrawEndShadowMapData );
DRAW_DATA_CHECK( FDrawUseShadowMapData );
DRAW_DATA_CHECK( FDrawPreviewShadowMapData );
DRAW_DATA_CHECK( FDrawUseShaderData );
DRAW_DATA_CHECK( FDrawShaderConstantsData );
DRAW_DATA_CHECK( FDrawShaderTextureData );
DRAW_DATA_CHECK( FDrawShaderOutputTargetData );
DRAW_DATA_CHECK( FDrawShaderVertex3D );
DRAW_DATA_CHECK( FDrawPrimitiveShader3DData );
DRAW_DATA_CHECK( FDrawShaderRectData );
DRAW_DATA_CHECK( FDrawShaderQuad3DData );
#undef DRAW_DATA_CHECK
static_assert( sizeof( FDrawVertex3D ) == 48 && sizeof( FDrawPrimitive3DData ) == 16, "unexpected padding in a draw command data type" );
// シェーダーの頂点は、DxLib の VERTEX3DSHADER（88 バイト）と同じ並びでないと、頂点シェーダーが読めない
static_assert( sizeof( FDrawShaderVertex3D ) == 88 && sizeof( FDrawPrimitiveShader3DData ) == 16 && sizeof( FDrawShaderRectData ) == 36, "unexpected padding in a draw command data type" );
static_assert( sizeof( FDrawBoxData ) == 24 && sizeof( FDrawSphere3DData ) == 28 && sizeof( FDrawModelData ) == 60, "unexpected padding in a draw command data type" );

//-----------------------------------------------------------------------------
// コマンドの並びの読み書き
//-----------------------------------------------------------------------------
namespace NDrawCommand
{
	// コマンド 1 つの最大の大きさ（ヘッダの 16bit に収まる範囲。長すぎる文字列は切る）
	constexpr int32 MaxWords = 0xFFFF;

	// 同時に効くライトの数の上限（DxLib の仕様。DxLib に最初からある 1 つのライトが有効なら、それも 1 つに数える）
	constexpr int32 MaxActiveLights = 6;

	FORCEINLINE uint32 MakeHeader( EDrawCommand Type, uint8 Flags, int32 NumWords )
	{
		return static_cast<uint32>( Type ) | ( static_cast<uint32>( Flags ) << 8 ) | ( static_cast<uint32>( NumWords ) << 16 );
	}
}

namespace NDrawPrimitive
{
	// 頂点（インデックスがあれば、インデックス）の数 Count が、つなぎ方 Type に使える数か。Lines は偶数、Triangles は 3 の倍数、帯・扇は 3 以上、折れ線は 2 以上。
	// DxLib は、余りの頂点を黙って捨てるが、記録するときは、使えない値にする
	constexpr bool IsValidCount( EDrawPrimitive Type, int32 Count )
	{
		switch ( Type )
		{
		case EDrawPrimitive::Points:
			return Count >= 1;
		case EDrawPrimitive::Lines:
			return Count >= 2 && Count % 2 == 0;
		case EDrawPrimitive::LineStrip:
			return Count >= 2;
		case EDrawPrimitive::Triangles:
			return Count >= 3 && Count % 3 == 0;
		case EDrawPrimitive::TriangleStrip:
		case EDrawPrimitive::TriangleFan:
			return Count >= 3;
		}
		return false;
	}
}

// コマンド 1 つの読み取り用の窓口
struct FDrawCommandView
{
	EDrawCommand Type = EDrawCommand::Box;
	uint8 Flags = 0;
	const uint32* Data = nullptr;   // ヘッダの次のワード
	int32 NumDataWords = 0;

	FORCEINLINE bool Has( uint8 Flag ) const { return ( Flags & Flag ) != 0; }

	// データが TData 1 つ分あるか（壊れた・短い命令を読まないための確認）
	template<typename TData>
	FORCEINLINE bool CanRead() const { return NumDataWords >= static_cast<int32>( sizeof( TData ) / 4 ); }

	template<typename TData>
	FORCEINLINE TData Read() const
	{
		TData Value;
		FMemory::Memcpy( &Value, Data, sizeof( TData ) );
		return Value;
	}

	// Text コマンドの文字列（'\0' 終端）
	FORCEINLINE const char* GetTextChars() const { return reinterpret_cast<const char*>( Data + sizeof( FDrawTextData ) / 4 ); }
	// TextFont コマンドの文字列（'\0' 終端）
	FORCEINLINE const char* GetFontTextChars() const { return reinterpret_cast<const char*>( Data + sizeof( FDrawTextFontData ) / 4 ); }
	// TextStyled コマンドの文字列（'\0' 終端）
	FORCEINLINE const char* GetStyledTextChars() const { return reinterpret_cast<const char*>( Data + sizeof( FDrawTextStyledData ) / 4 ); }
};

// 描画先の形式、長さと値を確認する。設定を使わない実行先も検査し、失敗時は出力を変更しない。
inline bool TryReadDrawTarget( const FDrawCommandView& Command, FDrawTargetWithDepthData& Out, FSceneBloom* OutBloom = nullptr, FSceneExposure* OutExposure = nullptr, uint32* OutViewId = nullptr )
{
	const bool bExposure = ( Command.Flags & FDrawTargetWithExposureData::Flag ) != 0; // ブルームとの組み合わせも同じ長さ。
	const bool bBloom = ( Command.Flags & FDrawTargetWithBloomData::Flag ) != 0; // 露出だけなら既定のブルームを変えない。
	if ( bExposure || bBloom )
	{
		const bool bMask = Command.Has( FDrawTargetWithExposureData::MaskFlag ); // 測光マスクは露出のある命令だけで使う。
		const int32 Size = bExposure ? sizeof( FDrawTargetWithExposureData ) : sizeof( FDrawTargetWithBloomData ); // 露出またはブルームの固定部分。
		const int32 Words = Size / 4 + ( bMask ? FSceneMeteringMask::WordCount : 0 ); // 可変部分を含めた正確な長さ。
		if ( ( bMask && !bExposure ) || ( Command.Flags & ~( FDrawTargetWithBloomData::Flag | FDrawTargetWithExposureData::Flag | FDrawTargetWithExposureData::MaskFlag ) ) != 0 || Command.NumDataWords != Words || !Command.Data )
		{
			return false;
		}
		FDrawTargetWithBloomData Data; // 画像とブルームを共通の手順で調べる。
		FSceneExposure Exposure; // すべてを調べてから呼び出し元に渡す。
		uint32 ViewId = 0; // 同じ画像に描く別の視点を区別する。
		if ( bExposure )
		{
			const auto Packet = Command.Read<FDrawTargetWithExposureData>(); // 記録時点の露出と描画先。
			// 1 バイトの列挙値へ変換する前に検査し、大きな番号が有効な方式に化けるのを防ぐ。
			if ( Packet.Mode > static_cast<uint32>( ESceneExposureMode::Histogram ) )
			{
				return false;
			}
			Exposure = { static_cast<ESceneExposureMode>( Packet.Mode ), Packet.Ev, Packet.AutoMinEv, Packet.AutoMaxEv, Packet.AutoKey, Packet.AutoSpeed, Packet.AutoLowPercent, Packet.AutoHighPercent, Packet.AutoSpeedUp, Packet.AutoSpeedDown };
			if ( bMask )
			{
				FMemory::Memcpy( Exposure.MeteringMask.Packed, Command.Data + Size / 4, sizeof( Exposure.MeteringMask.Packed ) );
			}
			if ( !Exposure.IsValid() )
			{
				return false;
			}
			ViewId = Packet.ViewId;
			Data = Packet.Target;
		}
		else
		{
			Data = Command.Read<FDrawTargetWithBloomData>();
		}
		const FSceneBloom Bloom{ Data.bEnabled == 1, Data.Intensity, Data.Threshold }; // プロセス共通の設定には書き込まない。
		if ( Data.Handle < 0 || ( Data.bEnabled != 0 && Data.bEnabled != 1 ) || !Bloom.IsValid() )
		{
			return false;
		}
		Out = { Data.Handle, -1 };
		if ( bBloom && OutBloom )
		{
			*OutBloom = Bloom;
		}
		if ( bExposure && OutExposure )
		{
			*OutExposure = Exposure;
		}
		if ( bExposure && OutViewId )
		{
			*OutViewId = ViewId;
		}
		return true;
	}
	if ( Command.Flags == 0 && Command.NumDataWords == sizeof( FDrawTargetData ) / 4 )
	{
		Out = { Command.Read<FDrawTargetData>().Handle, -1 };
		return true;
	}
	if ( Command.Flags != FDrawTargetWithDepthData::Flag || Command.NumDataWords != sizeof( FDrawTargetWithDepthData ) / 4 )
	{
		return false;
	}
	const auto Data = Command.Read<FDrawTargetWithDepthData>(); // 明示指定は有効な別々の描画先を必要とする。
	if ( Data.Handle < 0 || Data.DepthOwner < 0 || Data.Handle == Data.DepthOwner || ( Data.bClearColor != 0 && Data.bClearColor != 1 ) )
	{
		return false;
	}
	Out = Data;
	return true;
}

// Span のコマンドを先頭から順に Function( const FDrawCommandView& ) へ渡す
template<typename TFunction>
void ForEachDrawCommand( const FDrawSpan& Span, TFunction&& Function )
{
	const uint32* Word = Span.Words;
	const uint32* const End = Span.Words + Span.NumWords;
	while ( Word < End )
	{
		const uint32 Header = *Word;
		const int32 NumWords = static_cast<int32>( Header >> 16 );
		if ( NumWords < 1 || Word + NumWords > End )
		{
			break;   // 壊れた並び（起きないはず）
		}

		FDrawCommandView View;
		View.Type = static_cast<EDrawCommand>( Header & 0xFFu );
		View.Flags = static_cast<uint8>( ( Header >> 8 ) & 0xFFu );
		View.Data = Word + 1;
		View.NumDataWords = NumWords - 1;
		Function( View );
		Word += NumWords;
	}
}
