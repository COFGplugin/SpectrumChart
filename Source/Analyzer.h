#pragma once
#include <array>
#include <atomic>
#include <cmath>

// 26 bandas de 1/4 de octava con retención del máximo (RMS; una senoidal a escala completa = 0 dB).
class Analyzer
{
public:
    static constexpr int numBands = 26, numStages = 3, maxChannels = 2;
    static constexpr float silence = -200.0f;

    Analyzer()
    {
        const float defaults[numBands] = { 30,50,80,100,150,200,250,300,350,400,500,600,700,850,
                                           1000,1500,2000,2500,3000,4000,5000,6000,7000,8000,10000,12000 };
        for (int i = 0; i < numBands; ++i) { freq[i] = defaults[i]; peak[i] = silence; }
    }

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;
        smoothing = 1.0 - std::exp (-1.0 / (0.1 * sampleRate));   // 100 ms
        for (auto& b : bands) b = Band();
    }

    void setFrequency (int i, float hz) { freq[i] = hz; }
    void setFrozen (bool f)             { frozen = f; }
    bool isFrozen() const               { return frozen; }
    void reset()                        { resetRequest = true; }
    float getPeakDb (int i) const       { return peak[i]; }

    void process (const float* const* input, int numChannels, int numSamples)
    {
        const bool clear = resetRequest.exchange (false);
        const bool hold  = ! frozen;
        if (numChannels > maxChannels) numChannels = maxChannels;

        for (int i = 0; i < numBands; ++i)
        {
            auto& b = bands[i];
            const float f = freq[i];

            if (f != b.freq)        { b = Band(); design (b, f); peak[i] = silence; }
            else if (clear)         { b = Band(); design (b, f); }
            if (clear) peak[i] = silence;
            if (! b.active) continue;

            double best = 0.0;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                double ms = b.meanSquare[ch];
                for (int n = 0; n < numSamples; ++n)
                {
                    double x = input[ch][n];
                    for (int s = 0; s < numStages; ++s)
                    {
                        auto& z = b.state[ch][s];
                        const double y = b.b0 * x + z[0];
                        z[0] = z[1] - b.a1 * y;
                        z[1] = -b.b0 * x - b.a2 * y;
                        x = y;
                    }
                    ms += smoothing * (x * x - ms);
                    if (ms > best) best = ms;
                }
                b.meanSquare[ch] = ms;
            }

            if (hold && best > 1.0e-20)
            {
                const float db = (float) (10.0 * std::log10 (2.0 * best));
                if (db > peak[i]) peak[i] = db;
            }
        }
    }

private:
    struct Band
    {
        float freq = -1.0f;
        bool active = false;
        double b0 = 0, a1 = 0, a2 = 0;
        double state[maxChannels][numStages][2] = {};
        double meanSquare[maxChannels] = {};
    };

    void design (Band& b, float f) const
    {
        b.freq = f;
        b.active = f >= 10.0f && f < 0.45 * sampleRate;
        if (! b.active) return;

        const double pi = 3.14159265358979323846;
        const double totalQ = std::pow (2.0, 0.125) / (std::pow (2.0, 0.25) - 1.0);
        const double q = totalQ * std::sqrt (std::pow (2.0, 1.0 / numStages) - 1.0);
        const double w = 2.0 * pi * f / sampleRate;
        const double alpha = std::sin (w) / (2.0 * q);
        const double a0 = 1.0 + alpha;
        b.b0 = alpha / a0;
        b.a1 = -2.0 * std::cos (w) / a0;
        b.a2 = (1.0 - alpha) / a0;
    }

    std::array<Band, numBands> bands;
    std::atomic<float> freq[numBands], peak[numBands];
    std::atomic<bool> frozen { false }, resetRequest { false };
    double sampleRate = 48000.0, smoothing = 0.0;
};
