// SPDX-License-Identifier: MIT
#pragma once

// ゲームと DLL が更新ごとに交換する値。オブジェクトや関数の参照を渡さない。
struct FGameModuleFrame
{
	static constexpr const char* EntryPoint = "GetLiveGameModuleAPI"; // ゲーム用の関数表を取得する公開名。
	static constexpr const char* Migration = "MigrateLiveGameState"; // データの版が変わったときに探す変換関数の名前。
	static constexpr unsigned Version = 1; // 同じサイズでも項目の意味や順序を変えたら番号を進める。
	float DeltaSeconds = 0.0f; // 入力。前の更新からの秒数。
	float PlanetSpeed = 0.0f; // 出力。太陽の周りを惑星が回る速さ（度毎秒）。
	float MoonSpeed = 0.0f; // 出力。惑星を基準に月が回る速さ（度毎秒）。
	double ElapsedSeconds = 0.0; // 出力。最初の読み込みから引き継いだ実行秒数。
};
