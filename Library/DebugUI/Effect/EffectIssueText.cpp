// SPDX-License-Identifier: MIT
#include "EffectIssueText.h"

#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/Framework/Effect/Particle/ParticleEffect.h"

//=============================================================================
// エフェクトの警告とエラーを、設定欄と同じ言葉の日本語にする。
//   エフェクト全体の検証（FParticleEffectDefinition::Validate）は日本語の文も返すので、それを使う。
//   部品ごとの検証と読み込みの警告は、保存形式の項目名を含む 1 つの文なので、ここの表で置き換える。
//=============================================================================
namespace
{
	struct FIssueWord
	{
		const char* From;
		const char* To;
	};

	// 上から順に置き換える。ほかの名前を含む長い名前を、先に置く
	constexpr FIssueWord IssueWords[] =
	{
		{ "Flipbook: 有効な Flipbook には Sheet が必要です", "フリップブックを使うには、「シート」を選んでください" },
		{ "Distortion: 有効なUV歪みにはTextureが必要です", "UV のゆがみを使うには、「ノイズ画像」を選んでください" },
		{ "Flipbook: Flipbook ", "Flipbook" },
		{ "Mesh: Mesh ", "Mesh" },
		{ "Distortion: Distortion ", "Distortion" },
		{ "は有限の 0", "は 0" },
		{ "は有限の0", "は 0" },
		{ "は有限の正の", "は 0 より大きい" },
		{ "は有限で絶対値", "は絶対値" },
		{ "は有限で各", "は各" },
		{ "' is not a number or [min, max] (using the default)", "' は、数値か [最小, 最大] にしてください（既定値を使います）" },
		{ "' is not a colour like #RRGGBB or #RRGGBBAA (using the default)", "' は、#RRGGBB か #RRGGBBAA の形の色にしてください（既定値を使います）" },
		{ "' is not an object (using the default)", "' の書き方が正しくありません（既定値を使います）" },
		{ " is not an object (using the default emitter)", " の書き方が正しくありません（既定のエミッターを使います）" },
		{ "a burst that is not an object was skipped", "書き方が正しくないバーストを飛ばしました" },
		{ "' is not an array", "' は配列にしてください" },
		{ "' (using the default)", "' は使えない値です（既定値を使います）" },
		{ "unknown ", "" },
		{ "the effect is version ", "ファイルの形式のバージョンが新しすぎます: " },
		{ ", newer than this program's version ", "。このエディターで読めるのは次のバージョンまでです: " },
		{ "'Bursts'", "「バースト」" },
		{ "'Emitters'", "「エミッター」" },
		{ "'Shape'", "「形」" },
		{ "'Size'", "「大きさ」" },
		{ "'Color'", "「色」" },
		{ "'Lifetime'", "「寿命」" },
		{ "'Speed'", "「速さ」" },
		{ "'Angle'", "「始めの角度」" },
		{ "'Spin'", "「回転」" },
		{ "'Start'", "「始め」" },
		{ "'End'", "「終わり」" },
		{ "Validate で修正してください", "設定欄で直してください" },
		{ "None、Plane、Ringの", "「なし」「平面」「輪」の" },
		{ "Uniform、Radial、Vortex、Turbulenceの", "「一様」「放射」「渦」「乱れ」の" },
		{ "Lifetime または Seconds", "「寿命」か「秒」" },
		{ "AlphaまたはAdd", "「アルファ」か「加算」" },
		{ "true / false", "true か false" },
		{ "true/false", "true か false" },
		{ "trueまたはfalse", "true か false" },
		{ "曲線object", "曲線" },
		{ "曲線オブジェクト", "曲線" },
		{ "objectではありません", "{ } の形ではありません" },
		{ "object にしてください", "{ } の形にしてください" },
		{ "objectにしてください", "{ } の形にしてください" },
		{ "object である必要があります", "{ } の形にしてください" },
		{ "オブジェクトにしてください", "{ } の形にしてください" },
		{ "root型", "形式" },
		{ "MaterialEffect.Effect: ", "" },
		{ "MaterialEffect.MaterialIndex", "「マテリアルの番号」" },
		{ "MaterialEffect.TwoSided", "「両面」" },
		{ "MaterialEffect.Effect", "材質効果" },
		{ "MaterialEffect", "材質効果" },
		{ "Path.Tree.BranchAngleDegrees", "「枝の角度」" },
		{ "Path.Tree.BranchDelaySeconds", "「枝の遅れ」" },
		{ "Path.Tree.ChildBranches", "「枝ごとの小枝」" },
		{ "Path.Tree.GrowthSeconds", "「伸びる時間」" },
		{ "Path.Tree.StrokeInterval", "「放電の間隔」" },
		{ "Path.Tree.StrokeSeconds", "「放電の長さ」" },
		{ "Path.Tree.StrokeCount", "「放電の回数」" },
		{ "Path.Tree.Depth", "「枝分かれの深さ」" },
		{ "Path.Tree", "樹状の設定" },
		{ "StrokeInterval", "「放電の間隔」" },
		{ "TreeLightning の ", "樹状の雷の" },
		{ "Path.BranchLength", "「枝の長さの割合」" },
		{ "Path.BreakDistance", "「途切れる距離」" },
		{ "Path.UseTarget", "「目標へ届かせる」" },
		{ "Path.RefreshHz", "「形の更新」" },
		{ "Path.UVRepeat", "「UV の繰り返し」" },
		{ "Path.Segments", "「分割数」" },
		{ "Path.Branches", "「枝の数」" },
		{ "Path.Jitter", "「揺れの割合」" },
		{ "Path.Kind の表示方式", "「描き方」" },
		{ "Path.End", "「終点」" },
		{ "Mesh.InnerRadius", "「輪の内側の半径」" },
		{ "Mesh.Segments", "「輪の分割数」" },
		{ "Mesh.Rotation", "「メッシュの回転」" },
		{ "Mesh.Kind", "「メッシュの種類」" },
		{ "Mesh: InnerRadius", "メッシュ: 「輪の内側の半径」" },
		{ "Mesh: Segments", "メッシュ: 「輪の分割数」" },
		{ "Mesh: Rotation", "メッシュ: 「メッシュの回転」" },
		{ "ForceField.", "" },
		{ "ScrollSpeed", "「流れ」" },
		{ "FollowEmitter", "「エミッターに付いていく」" },
		{ "Acceleration", "「加速度」" },
		{ "Position", "「中心」" },
		{ "Frequency", "「細かさ」" },
		{ "Axis", "「軸」" },
		{ "Radius", "「半径」" },
		{ "Flipbook: ", "フリップブック: " },
		{ "Flipbook", "フリップブック" },
		{ "TimeMode", "「時間の基準」" },
		{ "Sheet", "「シート」" },
		{ "Clip", "「クリップ」" },
		{ "Distortion: UVScale", "UV のゆがみ: 「ゆがみの倍率」" },
		{ "Distortion: UVScroll", "UV のゆがみ: 「ゆがみの移動」" },
		{ "Distortion: Strength", "UV のゆがみ: 「ゆがみの強さ」" },
		{ "Distortion: Texture", "UV のゆがみ: 「ノイズ画像」" },
		{ "Distortion", "UV のゆがみ" },
		{ "DissolveEnabled", "「消失と縁を使う」" },
		{ "Dissolve", "「消失の変化」" },
		{ "EdgeEmission", "「縁の発光」" },
		{ "EdgeWidth", "「縁の幅」" },
		{ "EdgeColor", "「縁の色」" },
		{ "Emission", "「発光の変化」" },
		{ "MaskTexture", "「マスク画像」" },
		{ "MaskScale", "「マスクの倍率」" },
		{ "UVScale", "「UV の倍率」" },
		{ "UVScroll", "「UV の移動」" },
		{ "Effect.Duration", "「長さ」" },
		{ "Effect.Opacity", "「不透明度」" },
		{ "Effect.Blend", "「重ね方」" },
		{ "Effect.Loop", "「繰り返す」" },
		{ "Effect.Material", "材質効果" },
		{ "Appearance: Size", "見た目の変化: 「大きさの倍率」" },
		{ "Appearance: Color", "見た目の変化: 「色の倍率」" },
		{ "Appearance", "見た目の変化" },
		{ "Material", "材質効果" },
		{ "Interpolation", "「補間」" },
		{ "Time / RGBA", "「時刻」と「倍率」" },
		{ "Time / Value", "「時刻」と「値」" },
		{ ".Time", "の「時刻」" },
		{ ".Value の RGBA", "の「倍率」" },
		{ "Keys ", "キー" },
		{ "Strength", "「強さ」" },
		{ "Speed", "「再生の速さ」" },
		{ "Enabled", "「使う」" },
		{ "Texture", "「ノイズ画像」" },
		{ "Kind", "「種類」" },
		{ "ForceFields", "力場" },
		{ "Path", "リボンと雷" },
		{ "Mesh", "メッシュ" },
		{ "Blend", "「合成」" },
		{ "Space", "「座標」" },
		{ "Orient", "「向き」" },
		{ "Type", "「形」" },
		{ "Effect", "材質効果" },
	};

	bool HasAsciiLetter( const FString& Text )
	{
		for ( int32 Index = 0; Index < Text.Len(); ++Index )
		{
			const char Letter = Text[Index];
			if ( ( Letter >= 'A' && Letter <= 'Z' ) || ( Letter >= 'a' && Letter <= 'z' ) )
			{
				return true;
			}
		}
		return false;
	}

	// 「Prefix 番号 Suffix」を「Label 番号」に直す。ファイルの番号は 0 から、画面の番号は 1 から数える
	FString ReplaceNumbers( FString Text, const char* Prefix, const char* Suffix, const char* Label, int32 Count )
	{
		if ( !Text.Contains( Prefix ) )
		{
			return Text;
		}
		for ( int32 Index = Count - 1; Index >= 0; --Index )
		{
			Text = Text.Replace( FString::Printf( "%s%d%s", Prefix, Index, Suffix ), FString::Printf( "%s %d", Label, Index + 1 ) );
		}
		return Text;
	}
}

FString NDebugUI::GetEffectIssueText( const FString& Message )
{
	// 項目名を含まない文は、そのまま使える。問題の多いメッシュでも、毎フレームの置き換えで重くしない
	if ( FString( NEditorCulture::Get() ) != "ja" || !HasAsciiLetter( Message ) )
	{
		return Message;
	}
	FString Text = ReplaceNumbers( Message, "emitter #", "", "エミッター", FParticleEffectDefinition::MaxEmitters );
	Text = ReplaceNumbers( Text, "ForceFields[", "]", "力場", FEffectForceFieldDefinition::MaxFields );
	Text = ReplaceNumbers( Text, "Keys[", "]", "キー", FEffectScalarCurve::MaxKeys );
	for ( const FIssueWord& Word : IssueWords )
	{
		Text = Text.Replace( Word.From, Word.To );
	}
	// 名前をかぎ括弧で囲んだので、前後の空白を取る。「区分: 」の後ろは残す
	return Text.Replace( "」 ", "」" ).Replace( " 「", "「" ).Replace( ":「", ": 「" ).Replace( "材質効果: 材質効果: ", "材質効果: " );
}

FString NDebugUI::GetEffectIssueText( const FParticleIssue& Issue )
{
	const bool bJapanese = FString( NEditorCulture::Get() ) == "ja";
	return bJapanese && !Issue.JapaneseMessage.IsEmpty() ? Issue.JapaneseMessage : GetEffectIssueText( Issue.Message );
}
