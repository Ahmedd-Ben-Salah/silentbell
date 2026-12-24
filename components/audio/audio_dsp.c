#include <math.h>
#include <string.h>
#include "audio.h"
#include "dsps_fft2r.h"
#include "dsps_wind_hann.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"

#define F_MIN_HZ  100.0f
#define F_MAX_HZ  3900.0f
#define MV_PER_LSB (3100.0f / 4095.0f)

static const float band_edges[AUDIO_BANDS + 1] = { 100, 300, 600, 900, 1300, 1800, 2400, 3100, 3900 };

static float *hann;
static float *cplx;
static float *mag;
static bool ready;

float audio_band_lo(int b)
{
    return band_edges[b];
}

float audio_band_hi(int b)
{
    return band_edges[b + 1];
}

esp_err_t audio_dsp_init(void)
{
    if (ready) {
        return ESP_OK;
    }
    esp_err_t e = dsps_fft2r_init_fc32(NULL, AUDIO_WIN_N);
    if (e != ESP_OK) {
        return e;
    }
    hann = heap_caps_aligned_alloc(16, AUDIO_WIN_N * sizeof(float), MALLOC_CAP_INTERNAL);
    cplx = heap_caps_aligned_alloc(16, 2 * AUDIO_WIN_N * sizeof(float), MALLOC_CAP_INTERNAL);
    mag = heap_caps_malloc(AUDIO_BINS * sizeof(float), MALLOC_CAP_INTERNAL);
    if (hann == NULL || cplx == NULL || mag == NULL) {
        return ESP_ERR_NO_MEM;
    }
    dsps_wind_hann_f32(hann, AUDIO_WIN_N);
    ready = true;
    return ESP_OK;
}

const float *audio_spectrum(void)
{
    return mag;
}

void audio_analyze(const audio_window_t *w, float fs_hz, audio_feat_t *f)
{
    memset(f, 0, sizeof(*f));
    f->muted = w->muted;
    int64_t t0 = esp_timer_get_time();

    float mean = 0;
    for (int i = 0; i < AUDIO_WIN_N; i++) {
        mean += w->raw[i];
    }
    mean /= AUDIO_WIN_N;

    float acc = 0;
    for (int i = 0; i < AUDIO_WIN_N; i++) {
        float x = (w->raw[i] - mean) * MV_PER_LSB;
        acc += x * x;
        cplx[2 * i] = x * hann[i];
        cplx[2 * i + 1] = 0;
    }
    f->rms_mv = sqrtf(acc / AUDIO_WIN_N);

    dsps_fft2r_fc32(cplx, AUDIO_WIN_N);
    dsps_bit_rev_fc32(cplx, AUDIO_WIN_N);

    float bin_hz = fs_hz / AUDIO_WIN_N;
    int k_lo = (int)ceilf(F_MIN_HZ / bin_hz);
    int k_hi = (int)floorf(F_MAX_HZ / bin_hz);
    if (k_hi > AUDIO_BINS - 2) {
        k_hi = AUDIO_BINS - 2;
    }
    int k_peak = k_lo;
    float total = 0;
    for (int k = 0; k < AUDIO_BINS; k++) {
        float re = cplx[2 * k];
        float im = cplx[2 * k + 1];
        mag[k] = re * re + im * im;
        if (k >= k_lo && k <= k_hi) {
            total += mag[k];
            if (mag[k] > mag[k_peak]) {
                k_peak = k;
            }
        }
    }

    float a = mag[k_peak - 1], b = mag[k_peak], c = mag[k_peak + 1];
    float den = a - 2 * b + c;
    float delta = den != 0 ? 0.5f * (a - c) / den : 0;
    f->f0_hz = (k_peak + delta) * bin_hz;
    f->peak_db = 10.0f * log10f(b + 1e-9f);

    float near = 0;
    for (int k = k_peak - 3; k <= k_peak + 3; k++) {
        near += mag[k];
    }
    f->tonality = total > 0 ? near / total : 0;

    for (int bnd = 0; bnd < AUDIO_BANDS; bnd++) {
        int lo = (int)ceilf(band_edges[bnd] / bin_hz);
        int hi = (int)floorf(band_edges[bnd + 1] / bin_hz);
        float e = 0;
        for (int k = lo; k <= hi && k < AUDIO_BINS; k++) {
            e += mag[k];
        }
        f->band[bnd] = total > 0 ? e / total : 0;
    }
    f->fft_us = esp_timer_get_time() - t0;
}
