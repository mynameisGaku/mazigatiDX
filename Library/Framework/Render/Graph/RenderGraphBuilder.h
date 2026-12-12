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

#include "Library/Framework/Render/Types/RenderTargetTypes.h"

class FDrawContext;

class IRenderSurface;
class IRenderTextureResources;
class IRenderBufferResources;
class ITextureDrawSource;
class ITextureBackend;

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

	// 最後の利用パスを登録したら番号を返す。次の同条件の作成で再利用する。以後、古い用途で番号を渡さない。
	// 外部資源・初期値付き・未使用・二重返却は拒否する。新しい用途の先頭では必ず全面に書く。
	bool EndLifetime( FTextureResourceHandle Texture );
	bool EndLifetime( FImageHandle Image );
	bool EndLifetime( FBufferResourceHandle Buffer );
	// 直接実行または命令記録用の作業バッファ。長さは正の4の倍数で最大64 MiB。失敗時は無効値。
	FBufferResourceHandle CreateScratchBuffer( IRenderBufferResources& Owner, int32 NumBytes );
	FBufferResourceHandle CreateDrawScratchBuffer( IRenderBufferResources& Owner, int32 NumBytes );
	// 計算用の作業領域を宣言する。正の 4 バイト単位で最大 64 MiB。失敗時は無効値。
	// 作成元はグラフと記録済み命令の返却完了まで保持する。EndLifetime の指定は不要。
	FRenderGraphBufferHandle DeclareTransientBuffer( IRenderBufferResources& Owner, int32 NumBytes );
	// 確定したパス順で利用期間を調べ、実体を準備する。初回確保はゲームスレッドで行う。
	// Execute と Record からも呼ぶ。ワーカーへ渡す場合は最後の編集後に先に呼んでおく。
	bool PrepareTransientBuffers( FString* OutError = nullptr );
	// 現在の順序で準備済みの実体数。手動管理の作業領域を含めない。
	int32 GetTransientBufferCount() const;
	// 手動での再利用と、現在の割り当てで省けた実体の合計。Reset でゼロに戻る。
	int32 GetReuseCount() const;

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
		int32 Serial = 0; // 挿入や並べ替え後も変わらない登録順。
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
	FImageHandle OwnDrawImage( ITextureBackend& Owner, int32 Number, const FRenderTargetDesc& Desc, bool bCompute );
	// 記録用の計算パスで描画先や読み取り専用のバッファを上書きしないか調べる。
	bool CheckRecordedAccess( const FRenderGraphComputePassDesc& Pass ) const;
	// 命令に記録する画像の互換性を判定する情報。
	struct FRecordedImage
	{
		ITextureBackend* Owner; // 番号を発行した窓口。
		FRenderTargetDesc Desc; // 深度や形式を含めて照合する。
		bool bCompute; // 計算用の画像と描画先を区別する。
	};
	// 同一番号の使い道を分ける登録番号の半開区間。
	struct FInterval
	{
		int32 First; // この用途で登録できる最初のパス番号。
		int32 End; // 返却時のパス数。
	};
	// 一度でも返された資源の履歴。実体は従来どおりグラフまたは命令列が所有する。
	struct FLifetime
	{
		TArray<FInterval> Closed; // 終了した用途を順に保持する。
		int32 Start = 0; // 現在の用途の開始位置。返却中だけ INDEX_NONE。
	};
	// バッファの用途や初期データの取り違えを防ぐため作業用だけを登録する。
	struct FScratchBuffer
	{
		IRenderBufferResources* Owner; // 番号を発行した窓口。
		int32 Size; // 全面書き込みが必要なバイト数。
	};
	using FLifetimes = TMap<uint64, FLifetime>; // 画像とバッファで別々に管理する。
	// 並べ替えと寿命の検査で同じ読み書きの解釈を使う。
	template<typename TVisitor> void VisitUses( const FPass& Pass, TVisitor Visit ) const;
	// 現在の用途に一つ以上の利用パスがある場合だけ返却する。
	bool CloseLifetime( uint64 Key, bool bBuffer );
	// 実行順で用途が逆転したり、前の用途の内容を読んだりする場合は失敗する。
	bool ValidateLifetimes( FString* OutError ) const;
	// 同じ窓口で作った同一仕様の返却済み画像だけを再利用する。
	FTextureResourceHandle ReuseTexture( const FOwnedTexture& Info );
	FImageHandle ReuseDrawImage( ITextureBackend& Owner, const FRenderTargetDesc& Desc, bool bCompute );
	// 一致する作業バッファがない場合だけ指定の経路で新しく作る。
	FBufferResourceHandle AcquireScratchBuffer( IRenderBufferResources& Owner, int32 NumBytes, EPath Required );
	// 手動と自動の両方で同じ転送上限を使う。
	static bool IsScratchSizeValid( int32 NumBytes );
	// 一時領域も含めてバッファの登録上限を守る。
	int32 GetTransientRequestCount() const;
	// 作成元への返却をゲームスレッドで一度だけ行う共有参照を追加する。
	static void KeepResource( FDrawResourceOwners& Owners, TCallable<void()> Release );
	// グラフごとの論理番号と、準備が完了したときだけ使える割り当て。
	struct FTransientBuffers;
	TSharedPtr<FTransientBuffers> Transients; // 作業領域を宣言した場合だけ確保する。
	// 別のグラフや Reset 前の作業領域を拒否する。
	bool AcceptsBuffers( const FRenderGraphComputePassDesc& Pass ) const;
	// 計算パスの変更時に以前の実行順での割り当てを無効にする。
	void InvalidateTransientBuffers();
	// 作業領域の初回の読み取りや部分更新を拒否する。
	bool ValidateTransientBuffers( FString* OutError ) const;
	// 計算命令を作る間だけ論理番号を実体に置き換える。
	FBufferResourceHandle ResolveTransientBuffer( FRenderGraphBufferHandle Buffer ) const;
	// 記録先がグラフより長く生存する場合も、使用した実体を保持する。
	bool RetainTransientBuffers( FDrawContext& Draw ) const;
	FLifetimes ImageLifetimes; // 直接実行では GPU 番号、命令記録ではアセット番号。
	FLifetimes BufferLifetimes; // 画像と同じ番号でも別の履歴。
	TMap<uint64, FScratchBuffer> ScratchBuffers; // 初期データを受け取るバッファは含めない。
	int32 ReuseCount = 0; // 再利用に成功した総数。
	FDrawResourceOwners RecordedOwners; // 記録成功時に命令バッファと共有する。
	TMap<int32, FRecordedImage> RecordedImages; // 記録用の一時画像の用途と仕様。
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
