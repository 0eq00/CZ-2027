/*
  ==============================================================================
    PluginProcessor.h
    Casio CZ-1 Phase Distortion Synthesizer Audio Processor
  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include "CZ1Engine.h"
#include "CZ1Resampler.h"
#include <array>
#include <atomic>

class CZ1AudioProcessor : public juce::AudioProcessor
{
public:
    CZ1AudioProcessor();
    ~CZ1AudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

   #ifndef JucePlugin_PreferredChannelConfigurations
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
   #endif

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    bool loadSyxFile (const juce::File& file);
    bool loadSyxData (const void* data, size_t size, const juce::String& name);
    bool saveSyxBankToFile (const juce::File& file);
    void resetInitBank();

    bool loadPresetXmlFromFile (const juce::File& file);
    bool savePresetXmlToFile (const juce::File& file);
    static juce::File getDefaultPresetDirectory();

    bool loadWavetableFile (int lineIndex, const juce::File& file);
    void clearWavetable (int lineIndex);
    juce::String getWavetableFilePath (int lineIndex) const;

    CZ1Engine& getEngine() { return engine; }
    juce::CriticalSection& getEngineLock() { return engineLock; }
    void notifyLiveEdit() { engine.updateCurrentPresetLive(); }
    juce::MidiKeyboardState& getKeyboardState() { return keyboardState; }

    juce::AudioProcessorValueTreeState& getVTS() { return parameters; }
    uint64_t getStateRevision() const { return stateRevision.load(); }

    float getUiScale() const noexcept { return uiScale.load(); }
    void setUiScale (float newScale) noexcept { uiScale.store (juce::jlimit (0.7f, 2.0f, newScale)); }

    static constexpr int kScopeBufferSize = 1024;
    void copyScopeSamples (float* dest, int numSamples) const noexcept;

private:
    std::unique_ptr<juce::XmlElement> createStateXml();
    bool applyStateXml (const juce::XmlElement& xmlState);
    void pushScopeSample (float sample) noexcept;

    CZ1Engine engine;
    CZ1Resampler resampler;
    juce::MidiKeyboardState keyboardState;
    juce::CriticalSection engineLock;

    juce::AudioProcessorValueTreeState parameters;
    juce::AudioFormatManager formatManager;
    std::array<juce::String, 2> wtFilePaths;

    std::atomic<float>* volumeParam = nullptr;
    std::atomic<float>* chorusParam = nullptr;
    std::atomic<float>* chorusDepthParam = nullptr;
    std::atomic<float>* dcw1DepthOffsetParam = nullptr;
    std::atomic<float>* dcw2DepthOffsetParam = nullptr;
    std::atomic<float>* wt1SourceParam = nullptr;
    std::atomic<float>* wt2SourceParam = nullptr;
    std::atomic<float>* wt1PositionParam = nullptr;
    std::atomic<float>* wt2PositionParam = nullptr;
    std::atomic<float>* unisonVoicesParam = nullptr;
    std::atomic<float>* unisonDetuneParam = nullptr;
    std::atomic<float>* unisonMixParam = nullptr;
    std::atomic<float>* unisonSpreadParam = nullptr;
    std::atomic<float>* unisonWtSpreadParam = nullptr;
    std::atomic<uint64_t> stateRevision { 0 };
    std::atomic<float> uiScale { 1.0f };

    std::array<float, kScopeBufferSize> scopeBuffer {};
    std::atomic<int> scopeWritePos { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CZ1AudioProcessor)
};
