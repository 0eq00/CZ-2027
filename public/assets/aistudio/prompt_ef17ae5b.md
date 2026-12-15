【1. DSPエンジン側（CZ1Engine.h / CZ1Engine.cpp）】
- `Upd933Chip` プールを 2チップ（8ペア）から 8チップ（32ペア：`NUM_VOICE_PAIRS = 32`）の `std::array<Upd933Chip, 8> chips` に拡張し、7ボイスユニゾンで和音が弾けるようにしてください（`voicePairs` も32ペア分に拡張）。
- `NoteVoice` にステレオパン係数（`panL`, `panR`）と Wavetable 位置オフセット（`wtPositionOffset`）を追加してください。
- `CZ1Engine` に以下のパラメータのセッター/ゲッターを追加してください：
  - `unisonVoices` (int: 1〜7, デフォルト 1)
  - `unisonDetune` (float: 0.0f〜1.0f, デフォルト 0.25f)
  - `unisonSpread` (float: 0.0f〜1.0f, デフォルト 0.50f)
  - `unisonWtSpread` (float: 0.0f〜1.0f, デフォルト 0.0f)
- `triggerVoiceNoteOn` で `unisonVoices` 個の `NoteVoice` を同時に確保・発音し、各ユニゾンボイスに以下を適用してください：
  1. **Detune**: 中央のボイスを基準に外側へ非線形に広がる対称ピッチオフセット（7.9固定小数点、1半音=512）。
  2. **Stereo Pan**: `unisonSpread` に応じた左右パン係数（`panL`, `panR`）。
  3. **Initial Phase**: `unisonVoices > 1` のとき、発音時の位相干渉（破裂音）を防ぐためレジスタ `0x98 + v1` / `0x98 + v2` の初期位相をボイスごとに分散。
  4. **Wavetable Position Offset**: `unisonWtSpread` に応じて `wtPositionOffset` を分散し、Wavetable 描画時に `std::clamp(smoothedWtPositions[l] + v.wtPositionOffset, 0.0f, 1.0f)` を使用。
- `noteOff` / `setSustainPedal` では、該当 `midiNote` に紐づく全ユニゾンボイスを同時にリリースしてください。
- `renderNativeSample` では、各ボイスペアの出力を `panL`, `panR` で `totalLeft`, `totalRight` に合算し、`1.0f / std::sqrt(static_cast<float>(unisonVoices))` のゲイン補正をかけてから BBD コーラスおよび `softLimit` にステレオのまま渡してください（コーラスOFF時もユニゾンのステレオ広がりが維持されること）。

【2. プロセッサ側（PluginProcessor.h / PluginProcessor.cpp）】
- `createParameterLayout()` に以下 4つの APVTS パラメータを追加し、`rawParameterValue` ポインタを保持して `processBlock()` で毎ブロック `CZ1Engine` へ同期してください：
  - `"unisonVoices"` (`AudioParameterInt`, 1..7, default 1)
  - `"unisonDetune"` (`AudioParameterFloat`, 0.0f..1.0f, default 0.25f)
  - `"unisonSpread"` (`AudioParameterFloat`, 0.0f..1.0f, default 0.50f)
  - `"unisonWtSpread"` (`AudioParameterFloat`, 0.0f..1.0f, default 0.0f)
- `createStateXml()` と `applyStateXml()` にも上記4パラメータの保存・復元対応を追加してください。

【3. UI側（PluginEditor.h / PluginEditor.cpp）：LCD連動方式】
- `LcdScreen` enum に `EffectUnison` を追加し、ページ切り替え用の状態変数 `unisonPage`（`0`〜`3`）を追加してください。
- Column 1（EFFECTセクション）の 2x2 ボタンマトリクス（`x=24..194`）の下に `effectUnisonBtn`（ラベル `"UNISON"`）と対応する赤色LED（`drawLed`）を追加し、その下のチェックボックス群（`SOLO`〜`STEREO CHORUS`）および `CHORUS DEPTH` スライダーのY座標を下に調整して重ならないようにレイアウトしてください。
- `effectUnisonBtn` クリック時は、他の EFFECT ボタンと同様に `LcdScreen::EffectUnison` に遷移し、すでに `EffectUnison` 画面の場合は `unisonPage = (unisonPage + 1) % 4` でページ送りをしてください。
- `buildLcdState()` に `LcdScreen::EffectUnison` の 16x2 液晶表示を追加してください：
  - Page 0: 1行目 `"     UNISON"`, 2行目 `"   VOICES = " + juce::String(voices)`（1〜7）
  - Page 1: 1行目 `"     UNISON"`, 2行目 `"   DETUNE = " + fmt2(detune0to99)`（00〜99）
  - Page 2: 1行目 `"     UNISON"`, 2行目 `"   SPREAD = " + fmt2(spread0to99)`（00〜99）
  - Page 3: 1行目 `"     UNISON"`, 2行目 `" WT SPREAD = " + fmt2(wtSpread0to99)`（00〜99）
- `updateLcdInlineControls()`, `applyEffectAdjust(int delta)`, `cycleEffectField()` に `LcdScreen::EffectUnison` を組み込み、液晶下部の `-` / `+` / `FIELD`（`PG 1/4`〜`4/4`表記） / `HOME` ボタンで APVTS パラメータ経由で値を増減できるようにしてください（これにより DAW オートメーションとも完全連動します）。
