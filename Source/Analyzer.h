#pragma once
#include <array>
#include <atomic>
#include <cmath>
#include <complex>

// Máximo retenido del PICO de cada banda (una senoidal a escala completa = 0 dB).
// Filtros Butterworth de 1/4 de octava en una rejilla fija (50, 100, 200 Hz...): cada
// frecuencia de la gráfica lee la banda de la rejilla que la contiene.
class Analyzer
{
public:
    static constexpr int numBands = 26, numStages = 2, maxChannels = 2;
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
        for (auto& b : bands) b = Band();
    }

    void setFrequency (int i, float hz) { freq[i] = hz; }
    void setFrozen (bool f)             { frozen = f; }
    bool isFrozen() const               { return frozen; }
    void reset()                        { resetRequest = true; }
    float getPeakDb (int i) const       { return peak[i]; }
    float getFrequency (int i) const    { return freq[i]; }

    // Compensación estimada del brillo que se pierde al separar stems:
    // 0 dB hasta 2 kHz, +0.5 dB en 5 kHz y +1 dB desde 10 kHz.
    static float stemCompensationDb (float hz)
    {
        if (hz <= 2000.0f)  return 0.0f;
        if (hz >= 10000.0f) return 1.0f;
        return hz < 5000.0f ? 0.5f * std::log (hz / 2000.0f) / std::log (2.5f)
                            : 0.5f + 0.5f * std::log2 (hz / 5000.0f);
    }

    // Número entero de la gráfica. De 2 a 8 kHz redondea hacia arriba, para que el
    // brillo nunca se muestre por debajo de lo medido (queda como máximo 1 dB por encima).
    static int toDisplayDb (float db, float hz)
    {
        if (hz >= 2000.0f && hz <= 8000.0f) return (int) std::ceil (db - 0.05f);
        return (int) std::lround (db);
    }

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
                for (int n = 0; n < numSamples; ++n)
                {
                    double x = input[ch][n];
                    for (int s = 0; s < numStages; ++s)
                    {
                        auto& z = b.state[ch][s];
                        const double y = b.gain * x + z[0];
                        z[0] = z[1] - b.a1[s] * y;
                        z[1] = -b.gain * x - b.a2[s] * y;
                        x = y;
                    }
                    if (std::abs (x) > best) best = std::abs (x);
                }
            }

            if (hold && best > 1.0e-10)
            {
                const float db = (float) (20.0 * std::log10 (best));
                if (db > peak[i]) peak[i] = db;
            }
        }
    }

private:
    struct Band
    {
        float freq = -1.0f;
        bool active = false;
        double gain = 0, a1[numStages] = {}, a2[numStages] = {};
        double state[maxChannels][numStages][2] = {};
    };

    void design (Band& b, float f) const
    {
        b.freq = f;
        b.active = false;
        if (f < 10.0f) return;

        using C = std::complex<double>;
        const double pi = 3.14159265358979323846;
        const double low = 100.0 * std::pow (2.0, std::floor (4.0 * std::log2 (f / 100.0) + 1.0e-4) / 4.0);
        const double high = low * std::pow (2.0, 0.25);
        if (high >= 0.49 * sampleRate) return;
        b.active = true;

        // Pasabanda Butterworth de 4 polos por transformación bilineal.
        const double w1 = std::tan (pi * low / sampleRate), w2 = std::tan (pi * high / sampleRate);
        const double width = w2 - w1, w0sq = w1 * w2;
        const C half = 0.5 * width * std::polar (1.0, 0.75 * pi);
        const C root = std::sqrt (half * half - w0sq);
        const C poles[numStages] = { half + root, half - root };
        const C z = std::polar (1.0, 2.0 * std::atan (std::sqrt (w0sq)));

        double magnitude = 1.0;
        for (int s = 0; s < numStages; ++s)
        {
            const C p = (1.0 + poles[s]) / (1.0 - poles[s]);
            b.a1[s] = -2.0 * p.real();
            b.a2[s] = std::norm (p);
            magnitude *= std::abs ((z * z - 1.0) / (z * z + b.a1[s] * z + b.a2[s]));
        }
        b.gain = std::pow (magnitude, -1.0 / numStages);   // 0 dB en el centro
    }

    std::array<Band, numBands> bands;
    std::atomic<float> freq[numBands], peak[numBands];
    std::atomic<bool> frozen { false }, resetRequest { false };
    double sampleRate = 48000.0;
};
