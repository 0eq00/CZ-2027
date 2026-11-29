export const WAVETABLE_FRAME_SIZE = 2048;
export const WAVETABLE_MAX_FRAMES = 256;

export interface WavetableData {
  name: string;
  samples: Float32Array; // length = numFrames * 2048, mono, clamped [-1, 1]
  numFrames: number;     // 1..256
  sampleRate: number;    // original WAV header sample rate (informational only)
}

function readFourCC(view: DataView, offset: number): string {
  return String.fromCharCode(
    view.getUint8(offset),
    view.getUint8(offset + 1),
    view.getUint8(offset + 2),
    view.getUint8(offset + 3)
  );
}

/**
 * Raw RIFF WAV parser for Serum / Vital-compatible wavetables.
 * Reads raw PCM / IEEE Float samples directly without browser resampling so
 * 1 frame = 2048 samples is preserved bit-for-bit regardless of WAV sample rate
 * (e.g., 44.1 kHz, 48 kHz, 88.2 kHz, 96 kHz).
 */
export function parseWavetableArrayBuffer(buffer: ArrayBuffer, name: string): WavetableData {
  if (buffer.byteLength < 44) {
    throw new Error('WAV file is too small');
  }

  const view = new DataView(buffer);
  const riffId = readFourCC(view, 0);
  const waveId = readFourCC(view, 8);
  if (riffId !== 'RIFF' || waveId !== 'WAVE') {
    throw new Error('Unsupported file: expected RIFF/WAVE header');
  }

  let audioFormat = 0;
  let numChannels = 0;
  let sampleRate = 44100;
  let bitsPerSample = 0;
  let dataOffset = -1;
  let dataSize = 0;

  let offset = 12;
  const totalBytes = buffer.byteLength;

  while (offset + 8 <= totalBytes) {
    const chunkId = readFourCC(view, offset);
    const chunkSize = view.getUint32(offset + 4, true);
    const bodyStart = offset + 8;

    if (chunkId === 'fmt ' && bodyStart + 16 <= totalBytes) {
      audioFormat = view.getUint16(bodyStart, true);
      numChannels = view.getUint16(bodyStart + 2, true);
      sampleRate = view.getUint32(bodyStart + 4, true);
      bitsPerSample = view.getUint16(bodyStart + 14, true);

      // Handle WAVE_FORMAT_EXTENSIBLE (0xFFFE)
      if (audioFormat === 0xfffe && chunkSize >= 40 && bodyStart + 40 <= totalBytes) {
        const subFormatCode = view.getUint16(bodyStart + 24, true);
        audioFormat = subFormatCode; // 1 = PCM, 3 = IEEE float
      }
    } else if (chunkId === 'data') {
      dataOffset = bodyStart;
      dataSize = Math.min(chunkSize, totalBytes - bodyStart);
    }

    const paddedSize = chunkSize + (chunkSize & 1);
    if (paddedSize <= 0) break;
    offset = bodyStart + paddedSize;
  }

  if (dataOffset < 0 || dataSize <= 0) {
    throw new Error('WAV file has no audio data chunk');
  }
  if (numChannels < 1 || numChannels > 16) {
    throw new Error(`Unsupported channel count: ${numChannels}`);
  }
  if (audioFormat !== 1 && audioFormat !== 3) {
    throw new Error(`Unsupported WAV encoding format (code ${audioFormat}); expected PCM or IEEE Float`);
  }

  const bytesPerSample = Math.floor(bitsPerSample / 8);
  if (
    (audioFormat === 1 && ![1, 2, 3, 4].includes(bytesPerSample)) ||
    (audioFormat === 3 && ![4, 8].includes(bytesPerSample))
  ) {
    throw new Error(`Unsupported bit depth: ${bitsPerSample}-bit`);
  }

  const blockAlign = bytesPerSample * numChannels;
  const totalSourceSamples = Math.floor(dataSize / blockAlign);
  if (totalSourceSamples <= 0) {
    throw new Error('WAV data chunk contains zero samples');
  }

  const maxSamplesToRead = Math.min(totalSourceSamples, WAVETABLE_MAX_FRAMES * WAVETABLE_FRAME_SIZE);
  const mono = new Float32Array(maxSamplesToRead);
  const invChannels = 1.0 / numChannels;

  for (let i = 0; i < maxSamplesToRead; i++) {
    let sum = 0.0;
    const frameBytePos = dataOffset + i * blockAlign;

    for (let ch = 0; ch < numChannels; ch++) {
      const sampleBytePos = frameBytePos + ch * bytesPerSample;
      let s = 0.0;

      if (audioFormat === 3) {
        // IEEE Float
        s =
          bytesPerSample === 4
            ? view.getFloat32(sampleBytePos, true)
            : view.getFloat64(sampleBytePos, true);
      } else {
        // Integer PCM
        if (bytesPerSample === 1) {
          // 8-bit unsigned PCM (0..255)
          s = (view.getUint8(sampleBytePos) - 128) / 128.0;
        } else if (bytesPerSample === 2) {
          s = view.getInt16(sampleBytePos, true) / 32768.0;
        } else if (bytesPerSample === 3) {
          const b0 = view.getUint8(sampleBytePos);
          const b1 = view.getUint8(sampleBytePos + 1);
          const b2 = view.getUint8(sampleBytePos + 2);
          let val = b0 | (b1 << 8) | (b2 << 16);
          if (val & 0x800000) val |= ~0xffffff;
          s = val / 8388608.0;
        } else if (bytesPerSample === 4) {
          s = view.getInt32(sampleBytePos, true) / 2147483648.0;
        }
      }

      if (!Number.isFinite(s)) s = 0.0;
      sum += s;
    }

    const v = sum * invChannels;
    mono[i] = v < -1.0 ? -1.0 : v > 1.0 ? 1.0 : v;
  }

  // Build exact 2048-sample frames (up to 256 frames)
  if (maxSamplesToRead < WAVETABLE_FRAME_SIZE) {
    // Single-cycle WAV shorter than 2048 samples: linearly resample to 1 frame of 2048 samples
    const resampled = new Float32Array(WAVETABLE_FRAME_SIZE);
    for (let i = 0; i < WAVETABLE_FRAME_SIZE; i++) {
      const srcPos = (i / WAVETABLE_FRAME_SIZE) * maxSamplesToRead;
      const idx0 = Math.floor(srcPos) % maxSamplesToRead;
      const idx1 = (idx0 + 1) % maxSamplesToRead;
      const frac = srcPos - Math.floor(srcPos);
      resampled[i] = mono[idx0] + frac * (mono[idx1] - mono[idx0]);
    }
    return {
      name,
      samples: resampled,
      numFrames: 1,
      sampleRate,
    };
  }

  const numFrames = Math.min(WAVETABLE_MAX_FRAMES, Math.floor(maxSamplesToRead / WAVETABLE_FRAME_SIZE));
  const finalLength = numFrames * WAVETABLE_FRAME_SIZE;
  const trimmed = mono.length === finalLength ? mono : mono.slice(0, finalLength);

  return {
    name,
    samples: trimmed,
    numFrames,
    sampleRate,
  };
}

/**
 * Bilinear wavetable lookup matching CZ1Engine::WavetableSlot::sampleInterpolated:
 * - phaseNorm in [0.0, 1.0) -> multiplied by 2048.0, linear interpolation with cyclic wrap (& 2047)
 * - position in [0.0, 1.0]  -> linear morph interpolation across adjacent frames
 */
export function sampleWavetableInterpolated(
  wt: WavetableData,
  phaseNorm: number,
  position: number
): number {
  if (wt.numFrames <= 0 || wt.samples.length < WAVETABLE_FRAME_SIZE) return 0.0;

  let p = phaseNorm - Math.floor(phaseNorm);
  if (p < 0.0) p += 1.0;

  const idxF = p * WAVETABLE_FRAME_SIZE;
  const idx0 = Math.floor(idxF) & (WAVETABLE_FRAME_SIZE - 1);
  const idx1 = (idx0 + 1) & (WAVETABLE_FRAME_SIZE - 1);
  const fracS = idxF - Math.floor(idxF);

  const clampedPos = position < 0.0 ? 0.0 : position > 1.0 ? 1.0 : position;
  const frameF = clampedPos * (wt.numFrames - 1);
  const f0 = Math.min(Math.floor(frameF), wt.numFrames - 1);
  const f1 = Math.min(f0 + 1, wt.numFrames - 1);
  const fracF = frameF - f0;

  const base0 = f0 * WAVETABLE_FRAME_SIZE;
  const s0 = wt.samples[base0 + idx0] + fracS * (wt.samples[base0 + idx1] - wt.samples[base0 + idx0]);

  if (f0 === f1 || fracF <= 1e-6) return s0;

  const base1 = f1 * WAVETABLE_FRAME_SIZE;
  const s1 = wt.samples[base1 + idx0] + fracS * (wt.samples[base1 + idx1] - wt.samples[base1 + idx0]);
  return s0 + fracF * (s1 - s0);
}
