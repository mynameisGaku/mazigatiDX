// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/Map.h"
#include "Library/Core/Render/DrawResourceOwners.h"
#include "Library/Core/Render/ComputeTextureFormat.h"
#include "Library/Core/Render/RenderBufferShaderAccess.h"
#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Framework/Render/Graph/RenderGraphComputePassDesc.h"
#include "Library/Core/Render/RenderCommandContext.h"
#include "Library/Core/Types/Callable.h"
#include "Library/Framework/Render/Graph/RenderGraphPassDesc.h"
#include "Library/Framework/Render/Graph/RenderGraphDrawPassDesc.h"

class FDrawContext;

class IRenderSurface;
class IRenderTextureResources;
class IRenderBufferResources;
class ITextureDrawSource;
class ITextureBackend;
struct FRenderTargetDesc;

// フレーム内の画像と描画パスを集め、宣言を検査して登録順に実行する。所有スレッドから使う。
class CRenderGraphBuilder
{
public:
	// 実行中の一覧を入れ替えないよう、グラフ自体は複製・移動しない。
	CRenderGraphBuilder() = default;
	CRenderGraphBuilder( const CRenderGraphBuilder& ) = delete;
	CRenderGraphBuilder& operator=( const CRenderGraphBuilder& ) = delete;

	// 直接実行の番号と記録用の共有参照を返す。作成元の窓口より先に同じスレッドで破棄する。
	~CRenderGraphBuilder();
	// パスと登録をすべて外し、自分で作った資源だけを返す。実行中は何も変更せず失敗する。
	bool Reset();

	// 以下の作成は直接実行用。作成失敗は無効値。所有元は Reset またはグラフ破棄まで必要。
	// 色描画先を作る。最初のパスでは全面を消去するか、コピーで初期化する。
	FTextureResourceHandle CreateRenderTarget( IRenderTextureResources& Owner, int32 Width, int32 Height, ERenderTargetColorFormat Format = ERenderTargetColorFormat::RGBA8 );
	// D32 深度を作る。最初の使用時は必ず深度を消去する。
	FTextureResourceHandle CreateDepthTexture( IRenderTextureResources& Owner, int32 Width, int32 Height );
	// 未初期化の R8UNorm または R32UInt 一段を作る。計算パスで全面に書いてから読む。
	FTextureResourceHandle CreateComputeTexture( IRenderTextureResources& Owner, int32 Width, int32 Height, EComputeTextureFormat Format );
	// 初期画素を複写する RGBA8 計算画像。画素数は幅と高さの積に一致させる。
	FTextureResourceHandle CreateComputeTexture( IRenderTextureResources& Owner, int32 Width, int32 Height, TArrayView<const FColor32> Pixels );
	// 初期画素を複写する RGBA16F 計算画像。同じく寸法と画素数の不一致を拒む。
	FTextureResourceHandle CreateComputeTexture( IRenderTextureResources& Owner, int32 Width, int32 Height, TArrayView<const FColor> Pixels );
	// 初期値を複写した計算バッファを作る。長さは正の4の倍数。Read は書き込み不可。
	FBufferResourceHandle CreateBuffer( IRenderBufferResources& Owner, TArrayView<const uint8> Bytes, ERenderBufferShaderAccess Access );

	using PassCallback = TCallable<bool( const FRenderCommandContext& )>; // 描画先を借りる。失敗はfalseを返し、例外を投げない。

	using DrawCallback = TCallable<bool( FDrawContext& )>; // 宣言した画像を使い、描画先の開閉も含めて記録する。

	// 記録用の描画先を作る。任意の専用深度を含む。最初に Writes で全面を描く。失敗時は無効値。
	FImageHandle CreateDrawTarget( ITextureBackend& Owner, const FRenderTargetDesc& Desc );
	// 記録用の RGBA8 計算画像を作る。BindComputeImage で解決して全面に書く。失敗時は無効値。
	FImageHandle CreateDrawComputeImage( ITextureBackend& Owner, int32 Width, int32 Height );
	// 記録用の計算バッファ。初期値は空でない4バイト単位。作成元は命令を手放すまで保持する。
	FBufferResourceHandle CreateDrawBuffer( IRenderBufferResources& Owner, TArrayView<const uint8> Bytes, ERenderBufferShaderAccess Access );

	// アセット画像を取り込む。無効・重複・直接実行する GPU 資源との混在を拒む。
	bool ImportImage( FImageHandle Image, bool bHasContents );
	// 命令を記録するパスを末尾、または指定したパスの前後へ登録する。
	bool AddPass( const FRenderGraphDrawPassDesc& Desc, DrawCallback Callback );
	bool InsertPassBefore( const FString& Anchor, const FRenderGraphDrawPassDesc& Desc, DrawCallback Callback );
	bool InsertPassAfter( const FString& Anchor, const FRenderGraphDrawPassDesc& Desc, DrawCallback Callback );
	// 画像の宣言と位置を維持して、指定した記録処理だけを入れ替える。
	bool ReplaceDrawPass( const FString& Name, DrawCallback Callback );
	// 置換した処理では元のパスの GPU 計測区間を保証できない。
	bool HasDrawReplacements() const { return bReplaced; }
	// 依存を確認して一括記録する。失敗したら追加した命令を取り消し、後続を呼ばない。
	bool Record( FDrawContext& Draw, FString* OutError = nullptr );

	// 計算で使うバッファを取り込む。画像とは別に初期状態を検査する。
	bool ImportBuffer( FBufferResourceHandle Buffer, bool bHasContents );
	// 記録用グラフに登録済みの画像を所有元で解決する。同じ GPU 画像の別名は拒否し、失敗時は出力を保つ。
	bool BindComputeImage( FImageHandle Image, ITextureDrawSource& Source, FTextureResourceHandle& OutTexture );
	// 計算を末尾に追加する。登録した番号と用途はグラフが複写する。
	bool AddComputePass( const FRenderGraphComputePassDesc& Desc );
	// 指定した名前の直前に計算を追加する。名前が見つからなければ失敗する。
	bool InsertComputePassBefore( const FString& Anchor, const FRenderGraphComputePassDesc& Desc );
	// 指定した名前の直後に計算を追加する。名前が見つからなければ失敗する。
	bool InsertComputePassAfter( const FString& Anchor, const FRenderGraphComputePassDesc& Desc );
	// 同名の計算パスを宣言ごと置換する。描画とコピーの置換は拒否する。
	bool ReplaceComputePass( const FRenderGraphComputePassDesc& Desc );

	// 既存画像を取り込む。実行完了までは呼び出し側が資源を保持する。無効番号・重複は拒否。
	bool ImportTexture( FTextureResourceHandle Texture, bool bHasContents );
	// 末尾にパスを登録する。設定とコールバックはグラフが所有する。
	bool AddPass( const FRenderGraphPassDesc& Desc, PassCallback Callback );
	// 一意の名前で、対象パスの直前または直後に挿入する。
	bool InsertPassBefore( const FString& Anchor, const FRenderGraphPassDesc& Desc, PassCallback Callback );
	bool InsertPassAfter( const FString& Anchor, const FRenderGraphPassDesc& Desc, PassCallback Callback );
	// 同じ寸法・色形式の画像全体を複写するパスを末尾、または指定したパスの直後に登録する。
	// コピー元と先を取り込み、直前までにコピー元へ有効な内容を用意する。
	bool AddTextureCopyPass( const FString& Name, FTextureResourceHandle Source, FTextureResourceHandle Destination );
	bool InsertTextureCopyPassAfter( const FString& Anchor, const FString& Name, FTextureResourceHandle Source, FTextureResourceHandle Destination );
	// 描画パスの依存と順序を保ち、名前で処理だけを差し替える。
	bool ReplacePass( const FString& Name, PassCallback Callback );
	// 同じ名前と順序の位置で設定と処理を差し替える。存在しない名前は拒否。
	bool ReplacePass( const FRenderGraphPassDesc& Desc, PassCallback Callback );
	// 画像・バッファの依存順に並べ直す。循環や未登録参照などで失敗した場合は元の順序を保つ。
	bool SortByDependencies( FString* OutError = nullptr );
	// 未登録参照、初期化前の読み取り・保持、同一パス内の衝突を検査する。
	bool Validate( FString* OutError = nullptr ) const;
	// 全件を検査してから、フレーム内で一回ずつ実行する。途中失敗では後続を呼ばない。
	// コールバック内でパスを開閉せず、宣言した画像だけを使う。発行済み描画の取り消しは行わない。
	bool Execute( IRenderSurface& Surface, FString* OutError = nullptr );

private:
	// 計算とバッファだけでは実行方法を限定しない。最初の画像または描画パスで決める。
	enum class EPath : uint8
	{
		Undecided, // どちらの入口でも利用できる。
		Direct, // 描画面へ直接提出する。
		Draw // 描画命令へ記録する。
	};

	// 一つのパスの宣言。計算の配列は計算パスだけで確保する。
	struct FPass
	{
		FRenderGraphPassDesc Desc; // 登録時に複写した画像参照と描画先。
		PassCallback Callback; // 描画パスの処理。コピーでは空。
		FTextureResourceHandle CopySource; // 有効ならコピー専用パス。
		FTextureResourceHandle CopyDestination; // コピー先。
		FRenderGraphDrawPassDesc DrawDesc; // 記録するパスの画像宣言。直接実行では空。
		DrawCallback Draw; // FDrawContext に記録する場合だけ有効。
		TSharedPtr<const FRenderGraphComputePassDesc> Compute; // 計算の場合だけ宣言を保持する。
		// 登録方法に対応する宣言から名前を取得する。
		const FString& GetName() const { return Compute ? Compute->Name : ( Draw ? DrawDesc.Name : Desc.Name ); }
	};
	// 名前に対応する位置かINDEX_NONEを返す。
	int32 FindPass( const FString& Name ) const;
	// 位置・名前・登録上限を確認してから挿入する。
	bool InsertAt( int32 Position, FPass Pass );
	// グループ数とスロットを検査し、計算を指定位置に登録する。
	bool InsertComputeAt( int32 Position, const FRenderGraphComputePassDesc& Desc );
	// 画像宣言の長さと処理を確認し、命令を記録するパスを登録する。
	bool InsertDrawAt( int32 Position, const FRenderGraphDrawPassDesc& Desc, DrawCallback Callback );
	// 記録用の画像の読み書きと内容を保持する順序を確認する。
	bool ValidateDrawPasses( FString* OutError ) const;
	// コピーの宣言を検査して指定位置へ入れる。元と先が同じ場合は拒否する。
	bool InsertCopyAt( int32 Position, const FString& Name, FTextureResourceHandle Source, FTextureResourceHandle Destination );
	// 同じ画素形式でも、描画先と計算用の画像では許される書き込みが異なる。
	enum class ETextureUse : uint8
	{
		Color, // 色描画先。
		Depth, // D32 深度。
		Compute // 計算による書き込み。
	};
	// 自分で作成した画像の返却先と、実行前の用途照合に必要な情報。
	struct FOwnedTexture
	{
		IRenderTextureResources* Owner; // 作成時に使った窓口。
		ETextureUse Use; // 書き込み先の種類。
		EComputeTextureFormat Format; // コピーの互換性を調べるための形式。
		int32 Width; // 画像の幅。
		int32 Height; // 画像の高さ。
	};
	// グラフのバッファが持つ権限と返却先。
	struct FOwnedBuffer
	{
		IRenderBufferResources* Owner; // 作成時に使った窓口。
		ERenderBufferShaderAccess Access; // 計算から書き込めるか。
	};
	// 作成元に要求する前に混在、寸法、登録上限を検査する。
	bool CanCreateTexture( int32 Width, int32 Height ) const;
	// 新規画像だけを所有する。取り込めなかった場合は直ちに返却する。
	FTextureResourceHandle OwnTexture( FTextureResourceHandle Texture, const FOwnedTexture& Info, bool bHasContents );
	// 一時資源の用途とパス宣言を照合する。外から取り込んだ資源の情報は提出先が照合する。
	bool CheckOwnedResources( const FPass& Pass ) const;
	// 記録する画像を登録し、失敗した場合は作成元へ戻す。
	FImageHandle OwnDrawImage( ITextureBackend& Owner, int32 Number, bool bCompute );
	// 記録用の計算パスで描画先や読み取り専用のバッファを上書きしないか調べる。
	bool CheckRecordedAccess( const FRenderGraphComputePassDesc& Pass ) const;
	FDrawResourceOwners RecordedOwners; // 記録成功時に命令バッファと共有する。
	TMap<int32, bool> RecordedImages; // 一時画像のうち計算で書き込めるものだけ true。
	TMap<uint64, ERenderBufferShaderAccess> RecordedBuffers; // 記録用バッファの書き込み権限。
	static constexpr int32 MaxResources = 1024; // 画像とバッファ、それぞれの登録上限。
	TMap<uint64, FOwnedTexture> OwnedTextures; // 外部から借りた画像を含めない。
	TMap<uint64, FOwnedBuffer> OwnedBuffers; // 画像と同じ番号でも別に扱う。
	TArray<FPass> Passes; // 外部から指定した安定した順序。
	TMap<uint64, bool> Textures; // 取り込んだ画像と、実行前から有効な内容の有無。
	EPath Path = EPath::Undecided; // 直接実行と命令記録の混在を防ぐ。
	TMap<uint64, bool> Buffers; // 計算用バッファの初期内容の有無。
	TMap<uint64, int32> ComputeImages; // 計算が参照する GPU 画像からアセット番号への対応。
	TMap<int32, bool> Images; // 命令に記録するアセットの画像番号と初期内容。
	bool bReplaced = false; // 一度でも記録処理を差し替えたか。
	bool bExecuting = false; // 実行中の再入と変更を拒否する。
};
