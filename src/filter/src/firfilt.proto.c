/*
 * Copyright (c) 2007 - 2024 Joseph Gaeddert
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

//
// firfilt : finite impulse response (FIR) filter
//

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

// NOTE: using the window is about 27% slower, but fixes a valgrind issue
#define LIQUID_FIRFILT_USE_WINDOW   (1)

// firfilt object structure
struct FIRFILT(_s) {
    TC * h;             // filter coefficients array [size; h_len x 1]
    unsigned int h_len; // filter length

#if LIQUID_FIRFILT_USE_WINDOW
    // use window object for internal buffer
    WINDOW() w;
#else
    // use array as internal buffer (faster)
    TI * w;                 // internal buffer object
    unsigned int w_len;     // window length
    unsigned int w_mask;    // window index mask
    unsigned int w_index;   // window read index
#endif
    DOTPROD() dp;           // dot product object
    TC scale;               // output scaling factor
    int use_convolve_4x;    // use register-blocked 4-output block convolution
};

static int FIRFILT(_should_use_convolve_4x)(unsigned int _h_len)
{
    if (_h_len == 0 || _h_len > 256)
        return 0;

    struct liquid_cpuinfo_s impl =
    {
        .altivec = 0,
        .neon    = true,
        .mmx     = 0,
        .sse     = true,
        .sse2    = 0,
        .sse3    = 0,
        .ssse3   = 0,
        .sse41   = 0,
        .sse42   = 0,
        .avx     = true,
        .fma3    = 0,
        .avx2    = 0,
        .avx512  = true,
        .amx     = 0,
        .amx101  = 0,
        .amx102  = 0,
    };
    if (liquid_runtime_detect(&impl) == LIQUID_RUNTIME_PORT)
        return 1;
#if TC_COMPLEX==0 && TI_COMPLEX==0
    return _h_len <= 64;
#elif TC_COMPLEX==0 && TI_COMPLEX==1
    return _h_len <= 24;
#else
    return _h_len <= 32;
#endif
}

// create firfilt object
//  _h      :   coefficients (filter taps) [size: _n x 1]
//  _n      :   filter length
FIRFILT() FIRFILT(_create)(TC * _h,
                           unsigned int _n)
{
    // validate input
    if (_n == 0)
        return liquid_error_config("firfilt_%s_create(), filter length must be greater than zero", EXTENSION_FULL);

    // create filter object and initialize
    FIRFILT() q = (FIRFILT()) malloc(sizeof(struct FIRFILT(_s)));
    q->h_len = _n;
    q->h = (TC *) malloc((q->h_len)*sizeof(TC));

#if LIQUID_FIRFILT_USE_WINDOW
    // create window (internal buffer)
    q->w = WINDOW(_create)(q->h_len);
#else
    // initialize array for buffering
    q->w_len   = 1<<liquid_msb_index(q->h_len); // effectively 2^{floor(log2(len))+1}
    q->w_mask  = q->w_len - 1;
    q->w       = (TI *) malloc((q->w_len + q->h_len + 1)*sizeof(TI));
    q->w_index = 0;
#endif

    // move coefficients
    memmove(q->h, _h, (q->h_len)*sizeof(TC));

    // create dot product object with coefficients in reverse order
    q->dp = DOTPROD(_create_rev)(q->h, q->h_len);

    // set default scaling
    q->scale = 1;
    q->use_convolve_4x = FIRFILT(_should_use_convolve_4x)(q->h_len);

    // reset filter state (clear buffer)
    FIRFILT(_reset)(q);

    return q;
}

// create filter using Kaiser-Bessel windowed sinc method
//  _n      : filter length, _n > 0
//  _fc     : cutoff frequency, 0 < _fc < 0.5
//  _as     : stop-band attenuation [dB], _as > 0
//  _mu     : fractional sample offset, -0.5 < _mu < 0.5
FIRFILT() FIRFILT(_create_kaiser)(unsigned int _n,
                                  float        _fc,
                                  float        _as,
                                  float        _mu)
{

    // compute temporary array for holding coefficients
    float hf[_n];
    if (liquid_firdes_kaiser(_n, _fc, _as, _mu, hf) != LIQUID_OK)
        return liquid_error_config("firfilt_%s_create_kaiser(), invalid config", EXTENSION_FULL);

    // copy coefficients to type-specific array
    TC h[_n];
    unsigned int i;
    for (i=0; i<_n; i++)
        h[i] = (TC) hf[i];

    // 
    return FIRFILT(_create)(h, _n);
}

// create from square-root Nyquist prototype
//  _type   : filter type (e.g. LIQUID_FIRFILT_RRC)
//  _k      : nominal samples/symbol, _k > 1
//  _m      : filter delay [symbols], _m > 0
//  _beta   : rolloff factor, 0 < beta <= 1
//  _mu     : fractional sample offset,-0.5 < _mu < 0.5
FIRFILT() FIRFILT(_create_rnyquist)(int          _type,
                                    unsigned int _k,
                                    unsigned int _m,
                                    float        _beta,
                                    float        _mu)
{
    // generate square-root Nyquist filter
    unsigned int h_len = 2*_k*_m + 1;
    float hf[h_len];
    if (liquid_firdes_prototype(_type,_k,_m,_beta,_mu,hf) != LIQUID_OK)
        return liquid_error_config("firfilt_%s_create_rnyquist(), invalid configuration", EXTENSION_FULL);

    // copy coefficients to type-specific array (e.g. float complex)
    unsigned int i;
    TC hc[h_len];
    for (i=0; i<h_len; i++)
        hc[i] = hf[i];

    // return filter object and return
    return FIRFILT(_create)(hc, h_len);
}

// Create object from Parks-McClellan algorithm prototype
//  _h_len  : filter length, _h_len > 0
//  _fc     : cutoff frequency, 0 < _fc < 0.5
//  _as     : stop-band attenuation [dB], _as > 0
FIRFILT() FIRFILT(_create_firdespm)(unsigned int _h_len,
                                    float        _fc,
                                    float        _as)
{
    // generate square-root Nyquist filter
    float hf[_h_len];
    if (firdespm_lowpass(_h_len,_fc,_as,0,hf) != LIQUID_OK)
        return liquid_error_config("firfilt_%s_create_firdespm(), invalid config", EXTENSION_FULL);

    // copy coefficients to type-specific array (e.g. float complex)
    // and scale by filter bandwidth to be consistent with other lowpass prototypes
    unsigned int i;
    TC hc[_h_len];
    for (i=0; i<_h_len; i++)
        hc[i] = hf[i] * 0.5f / _fc;

    // return filter object and return
    return FIRFILT(_create)(hc, _h_len);
}

// create rectangular filter prototype
FIRFILT() FIRFILT(_create_rect)(unsigned int _n)
{
    // validate input
    if (_n == 0 || _n > 1024)
        return liquid_error_config("firfilt_%s_create_rect(), filter length must be in [1,1024]", EXTENSION_FULL);

    // create coefficients array
    unsigned int i;
    TC h[_n];
    for (i=0; i<_n; i++)
        h[i] = 1;

    // return filter object and return
    return FIRFILT(_create)(h, _n);
}

// create DC blocking filter
FIRFILT() FIRFILT(_create_dc_blocker)(unsigned int _m,
                                      float        _as)
{
    // create float array coefficients and design filter
    unsigned int h_len = 2*_m+1;
    float        hf[h_len];
    if (liquid_firdes_notch(_m, 0, _as, hf) != LIQUID_OK)
        return liquid_error_config("firfilt_%s_create_dc_blocker(), invalid config",EXTENSION_FULL);

    // copy coefficients to type-specific array
    TC h[h_len];
    unsigned int i;
    for (i=0; i<h_len; i++)
        h[i] = (TC) hf[i];

    // return filter object and return
    return FIRFILT(_create)(h, h_len);
}

// create notch filter
FIRFILT() FIRFILT(_create_notch)(unsigned int _m,
                                 float        _as,
                                 float        _f0)
{
    // create float array coefficients and design filter
    unsigned int i;
    unsigned int h_len = 2*_m+1;    // filter length
    float        hf[h_len];         // prototype filter with float coefficients
    TC           h [h_len];         // output filter with type-specific coefficients
#if TC_COMPLEX
    // design notch filter as DC blocker, then mix to appropriate frequency
    if (liquid_firdes_notch(_m, 0, _as, hf) != LIQUID_OK)
        return liquid_error_config("firfilt_%s_create_notch(), invalid config",EXTENSION_FULL);
    for (i=0; i<h_len; i++) {
        float phi = 2.0f * M_PI * _f0 * ((float)i - (float)_m);
        h[i] = cexpf(_Complex_I*phi) * (TC) hf[i];
    }
#else
    // design notch filter for real-valued coefficients directly
    if (liquid_firdes_notch(_m, _f0, _as, hf) != LIQUID_OK)
        return liquid_error_config("firfilt_%s_create_notch(), invalid config",EXTENSION_FULL);
    for (i=0; i<h_len; i++)
        h[i] = hf[i];
#endif

    // return filter object and return
    return FIRFILT(_create)(h, h_len);
}

// re-create firfilt object
//  _q      :   original firfilt object
//  _h      :   new coefficients [size: _n x 1]
//  _n      :   new filter length
FIRFILT() FIRFILT(_recreate)(FIRFILT() _q,
                             TC * _h,
                             unsigned int _n)
{
    // reallocate memory array if filter length has changed
    if (_n != _q->h_len) {
        // reallocate memory
        _q->h_len = _n;
        _q->h = (TC*) realloc(_q->h, (_q->h_len)*sizeof(TC));

#if LIQUID_FIRFILT_USE_WINDOW
        // recreate window object, preserving internal state
        _q->w = WINDOW(_recreate)(_q->w, _q->h_len);
#else
        // free old array
        free(_q->w);

        // initialize array for buffering
        _q->w_len   = 1<<liquid_msb_index(_q->h_len);   // effectively 2^{floor(log2(len))+1}
        _q->w_mask  = _q->w_len - 1;
        // FIXME: valgrind is complaining about an uninitialized variable in the following malloc line
        _q->w       = (TI *) malloc((_q->w_len + _q->h_len + 1)*sizeof(TI));
        _q->w_index = 0;
#endif
    }

    // move coefficients
    memmove(_q->h, _h, (_q->h_len)*sizeof(TC));

    // re-create dot product object with coefficients in reverse order
    _q->dp = DOTPROD(_recreate_rev)(_q->dp, _q->h, _q->h_len);
    _q->use_convolve_4x = FIRFILT(_should_use_convolve_4x)(_q->h_len);

    return _q;
}

// copy object
FIRFILT() FIRFILT(_copy)(FIRFILT() q_orig)
{
    // validate input
    if (q_orig == NULL)
        return liquid_error_config("firfilt_%s_copy(), object cannot be NULL", EXTENSION_FULL);

    // create filter object and copy base parameters
    FIRFILT() q_copy = (FIRFILT()) malloc(sizeof(struct FIRFILT(_s)));
    memmove(q_copy, q_orig, sizeof(struct FIRFILT(_s)));

    // copy filter coefficients
    q_copy->h = (TC *) liquid_malloc_copy(q_orig->h, q_orig->h_len, sizeof(TC));

#if LIQUID_FIRFILT_USE_WINDOW
    // copy window
    q_copy->w = WINDOW(_copy)(q_orig->w);
#else
    // initialize array for buffering
    q_copy->w = (TI *) liquid_malloc_copy(q_orig->w, q_orig->w_len, sizeof(TI));
#endif

    // copy dot product object and return
    q_copy->dp    = DOTPROD(_copy)(q_orig->dp);
    return q_copy;
}

// destroy firfilt object
int FIRFILT(_destroy)(FIRFILT() _q)
{
#if LIQUID_FIRFILT_USE_WINDOW
    WINDOW(_destroy)(_q->w);
#else
    free(_q->w);
#endif
    DOTPROD(_destroy)(_q->dp);
    free(_q->h);
    free(_q);
    return LIQUID_OK;
}

// reset internal state of filter object
int FIRFILT(_reset)(FIRFILT() _q)
{
#if LIQUID_FIRFILT_USE_WINDOW
    return WINDOW(_reset)(_q->w);
#else
    unsigned int i;
    for (i=0; i<_q->w_len; i++)
        _q->w[i] = 0.0;
    _q->w_index = 0;
    return LIQUID_OK;
#endif
}

// print filter object internals (taps, buffer)
int FIRFILT(_print)(FIRFILT() _q)
{
    printf("<liquid.firfilt_%s, len=%un", EXTENSION_FULL, _q->h_len);
    printf(", scale=");
    PRINTVAL_TC(_q->scale,%12.8f);
    printf(">\n");
    return LIQUID_OK;
}

// set output scaling for filter
int FIRFILT(_set_scale)(FIRFILT() _q,
                        TC        _scale)
{
    _q->scale = _scale;
    return LIQUID_OK;
}

// get output scaling for filter
int FIRFILT(_get_scale)(FIRFILT() _q,
                        TC *      _scale)
{
    *_scale = _q->scale;
    return LIQUID_OK;
}

// push sample into filter object's internal buffer
//  _q      :   filter object
//  _x      :   input sample
int FIRFILT(_push)(FIRFILT() _q,
                   TI        _x)
{
#if LIQUID_FIRFILT_USE_WINDOW
    return WINDOW(_push)(_q->w, _x);
#else
    // increment index
    _q->w_index++;

    // wrap around pointer
    _q->w_index &= _q->w_mask;

    // if pointer wraps around, copy excess memory
    if (_q->w_index == 0)
        memmove(_q->w, _q->w + _q->w_len, (_q->h_len)*sizeof(TI));

    // append value to end of buffer
    _q->w[_q->w_index + _q->h_len - 1] = _x;
    return LIQUID_OK;
#endif
}

// Write block of samples into filter object's internal buffer
//  _q      : filter object
//  _x      : buffer of input samples, [size: _n x 1]
//  _n      : number of input samples
int FIRFILT(_write)(FIRFILT()    _q,
                    TI *         _x,
                    unsigned int _n)
{
#if LIQUID_FIRFILT_USE_WINDOW
    return WINDOW(_write)(_q->w, _x, _n);
#else
    // TODO: be smarter about this
    unsigned int i;
    for (i=0; i<_n; i++) {
        int rc = FIRFILT(_push)(_q, _x[i]);
        if (rc != LIQUID_OK)
            return rc;
    }
    return LIQUID_OK;
#endif
}

// compute output sample (dot product between internal
// filter coefficients and internal buffer)
//  _q      :   filter object
//  _y      :   output sample pointer
int FIRFILT(_execute)(FIRFILT() _q,
                      TO *      _y)
{
    // read buffer (retrieve pointer to aligned memory array)
#if LIQUID_FIRFILT_USE_WINDOW
    TI *r;
    WINDOW(_read)(_q->w, &r);
#else
    TI *r = _q->w + _q->w_index;
#endif

    // execute dot product
    DOTPROD(_execute)(_q->dp, r, _y);

    // apply scaling factor
    *_y *= _q->scale;
    return LIQUID_OK;
}

// run on single sample
int FIRFILT(_execute_one)(FIRFILT() _q,
                          TI        _x,
                          TO *      _y)
{
    FIRFILT(_push)(_q, _x);
    return FIRFILT(_execute)(_q, _y);
}

// execute the filter on a block of input samples; the
// input and output buffers may be the same
//  _q      : filter object
//  _x      : pointer to input array [size: _n x 1]
//  _n      : number of input, output samples
//  _y      : pointer to output array [size: _n x 1]
static inline void FIRFILT(_convolve_4x)(const TC * restrict _h_rev,
                                         unsigned int        _h_len,
                                         const TI * restrict _xb,
                                         TO * restrict       _yp,
                                         unsigned int        _m,
                                         TC                  _scale)
{
    unsigned int j = 0, k;
    unsigned int m4 = _m & ~3u;
#if TC_COMPLEX==0 && TI_COMPLEX==0
    const float * restrict hr = (const float *)_h_rev;
    const float * restrict xb = (const float *)_xb;
    float * restrict yp = (float *)_yp;
    const float sc = _scale;
    for (; j < m4; j += 4) {
        float a0 = 0.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
        const float * restrict xj = xb + j;
        for (k = 0; k < _h_len; k++) {
            float hk = hr[k];
            a0 += hk * xj[k + 0];
            a1 += hk * xj[k + 1];
            a2 += hk * xj[k + 2];
            a3 += hk * xj[k + 3];
        }
        yp[j + 0] = a0 * sc;
        yp[j + 1] = a1 * sc;
        yp[j + 2] = a2 * sc;
        yp[j + 3] = a3 * sc;
    }
    for (; j < _m; j++) {
        float a0 = 0.0f;
        const float * restrict xj = xb + j;
        for (k = 0; k < _h_len; k++)
            a0 += hr[k] * xj[k];
        yp[j] = a0 * sc;
    }
#elif TC_COMPLEX==0 && TI_COMPLEX==1
    const float * restrict hr = (const float *)_h_rev;
    const float * restrict xb = (const float *)_xb;
    float * restrict yp = (float *)_yp;
    const float sc = _scale;
    for (; j < m4; j += 4) {
        float r0 = 0.0f, i0 = 0.0f, r1 = 0.0f, i1 = 0.0f;
        float r2 = 0.0f, i2 = 0.0f, r3 = 0.0f, i3 = 0.0f;
        const float * restrict xj = xb + 2 * j;
        for (k = 0; k < _h_len; k++) {
            float hk = hr[k];
            const float * xk = xj + 2 * k;
            r0 += hk * xk[0]; i0 += hk * xk[1];
            r1 += hk * xk[2]; i1 += hk * xk[3];
            r2 += hk * xk[4]; i2 += hk * xk[5];
            r3 += hk * xk[6]; i3 += hk * xk[7];
        }
        yp[2*(j + 0) + 0] = r0 * sc; yp[2*(j + 0) + 1] = i0 * sc;
        yp[2*(j + 1) + 0] = r1 * sc; yp[2*(j + 1) + 1] = i1 * sc;
        yp[2*(j + 2) + 0] = r2 * sc; yp[2*(j + 2) + 1] = i2 * sc;
        yp[2*(j + 3) + 0] = r3 * sc; yp[2*(j + 3) + 1] = i3 * sc;
    }
    for (; j < _m; j++) {
        float r0 = 0.0f, i0 = 0.0f;
        const float * restrict xj = xb + 2 * j;
        for (k = 0; k < _h_len; k++) {
            float hk = hr[k];
            r0 += hk * xj[2*k + 0];
            i0 += hk * xj[2*k + 1];
        }
        yp[2*j + 0] = r0 * sc;
        yp[2*j + 1] = i0 * sc;
    }
#else
    const float * restrict hc = (const float *)_h_rev;
    const float * restrict xb = (const float *)_xb;
    float * restrict yp = (float *)_yp;
    const float sr = crealf(_scale), si = cimagf(_scale);
    for (; j < m4; j += 4) {
        float r0 = 0.0f, i0 = 0.0f, r1 = 0.0f, i1 = 0.0f;
        float r2 = 0.0f, i2 = 0.0f, r3 = 0.0f, i3 = 0.0f;
        const float * restrict xj = xb + 2 * j;
        for (k = 0; k < _h_len; k++) {
            float hkr = hc[2*k + 0];
            float hki = hc[2*k + 1];
            const float * xk = xj + 2 * k;
            r0 += hkr * xk[0] - hki * xk[1]; i0 += hkr * xk[1] + hki * xk[0];
            r1 += hkr * xk[2] - hki * xk[3]; i1 += hkr * xk[3] + hki * xk[2];
            r2 += hkr * xk[4] - hki * xk[5]; i2 += hkr * xk[5] + hki * xk[4];
            r3 += hkr * xk[6] - hki * xk[7]; i3 += hkr * xk[7] + hki * xk[6];
        }
        yp[2*(j+0)+0] = r0*sr - i0*si; yp[2*(j+0)+1] = r0*si + i0*sr;
        yp[2*(j+1)+0] = r1*sr - i1*si; yp[2*(j+1)+1] = r1*si + i1*sr;
        yp[2*(j+2)+0] = r2*sr - i2*si; yp[2*(j+2)+1] = r2*si + i2*sr;
        yp[2*(j+3)+0] = r3*sr - i3*si; yp[2*(j+3)+1] = r3*si + i3*sr;
    }
    for (; j < _m; j++) {
        float r0 = 0.0f, i0 = 0.0f;
        const float * restrict xj = xb + 2 * j;
        for (k = 0; k < _h_len; k++) {
            float hkr = hc[2*k + 0], hki = hc[2*k + 1];
            float xr = xj[2*k + 0], xi = xj[2*k + 1];
            r0 += hkr * xr - hki * xi;
            i0 += hkr * xi + hki * xr;
        }
        yp[2*j+0] = r0*sr - i0*si;
        yp[2*j+1] = r0*si + i0*sr;
    }
#endif
}

static inline void FIRFILT(_convolve_dp)(DOTPROD()    _dp,
                                         TI *         _xb,
                                         TO *         _yp,
                                         unsigned int _m,
                                         TC           _scale)
{
    unsigned int j;
    for (j = 0; j < _m; j++) {
        TO y;
        DOTPROD(_execute)(_dp, _xb + j, &y);
        _yp[j] = y * _scale;
    }
}

int FIRFILT(_execute_block)(FIRFILT()    _q,
                            TI *         _x,
                            unsigned int _n,
                            TO *         _y)
{
    if (_n == 0)
        return LIQUID_OK;

#if LIQUID_FIRFILT_USE_WINDOW
    const unsigned int h_len = _q->h_len;
    const int non_overlapping =
        ((const char *)_y >= (const char *)(_x + _n)) ||
        ((const char *)(_y + _n) <= (const char *)_x);

    if (_n >= 4 && _q->use_convolve_4x) {
        TC h_rev[256];
        unsigned int k;
        for (k = 0; k < h_len; k++)
            h_rev[k] = _q->h[h_len - 1 - k];

        if (non_overlapping && _n >= h_len) {
            if (h_len > 1) {
                TI edge[512];
                TI * r;
                WINDOW(_read)(_q->w, &r);
                memcpy(edge, r + 1, (h_len - 1) * sizeof(TI));
                memcpy(edge + (h_len - 1), _x, (h_len - 1) * sizeof(TI));
                FIRFILT(_convolve_4x)(h_rev, h_len, edge, _y, h_len - 1, _q->scale);
            }
            FIRFILT(_convolve_4x)(h_rev, h_len, _x, _y + (h_len - 1), _n - (h_len - 1), _q->scale);
            WINDOW(_write)(_q->w, _x + (_n - h_len), h_len);
            return LIQUID_OK;
        }

        // Chunked scratch-buffer path (safe for in-place _x == _y or _n < h_len)
        enum { FIR_BLOCK_CHUNK = 256 };
        TI buf[256 + FIR_BLOCK_CHUNK];
        TI * r;
        WINDOW(_read)(_q->w, &r);
        if (h_len > 1)
            memcpy(buf, r + 1, (h_len - 1) * sizeof(TI));

        unsigned int pos = 0;
        unsigned int last_m = 0;
        while (pos < _n) {
            unsigned int m = _n - pos;
            if (m > FIR_BLOCK_CHUNK)
                m = FIR_BLOCK_CHUNK;
            memcpy(buf + (h_len - 1), _x + pos, m * sizeof(TI));
            FIRFILT(_convolve_4x)(h_rev, h_len, buf, _y + pos, m, _q->scale);
            pos += m;
            last_m = m;
            if (pos < _n && h_len > 1)
                memmove(buf, buf + m, (h_len - 1) * sizeof(TI));
        }
        WINDOW(_write)(_q->w, buf + (last_m - 1), h_len);
        return LIQUID_OK;
    }

    // Zero-copy contiguous dotprod path for long SIMD filters
    if (non_overlapping && _n >= h_len) {
        unsigned int i;
        if (h_len > 1) {
            if (h_len <= 256) {
                TI edge[512];
                TI * r;
                WINDOW(_read)(_q->w, &r);
                memcpy(edge, r + 1, (h_len - 1) * sizeof(TI));
                memcpy(edge + (h_len - 1), _x, (h_len - 1) * sizeof(TI));
                FIRFILT(_convolve_dp)(_q->dp, edge, _y, h_len - 1, _q->scale);
            } else {
                for (i = 0; i < h_len - 1; i++) {
                    FIRFILT(_push)(_q, _x[i]);
                    FIRFILT(_execute)(_q, &_y[i]);
                }
            }
        }
        FIRFILT(_convolve_dp)(_q->dp, _x, _y + (h_len - 1), _n - (h_len - 1), _q->scale);
        WINDOW(_write)(_q->w, _x + (_n - h_len), h_len);
        return LIQUID_OK;
    }
#endif

    unsigned int i;
    for (i=0; i<_n; i++) {
        // push sample into filter
        FIRFILT(_push)(_q, _x[i]);

        // compute output sample
        FIRFILT(_execute)(_q, &_y[i]);
    }
    return LIQUID_OK;
}

// get filter length
unsigned int FIRFILT(_get_length)(FIRFILT() _q)
{
    return _q->h_len;
}

// Get pointer to coefficients array
const TC * FIRFILT(_get_coefficients)(FIRFILT() _q)
{
    return (const TC *) _q->h;
}

// Copy internal coefficients to external buffer
int FIRFILT(_copy_coefficients)(FIRFILT() _q,
                                TC *      _h)
{
    // internal coefficients are stored in normal order
    memmove(_h, _q->h, (_q->h_len)*sizeof(TC));
    return LIQUID_OK;
}

// compute complex frequency response
//  _q      :   filter object
//  _fc     :   frequency
//  _H      :   output frequency response
int FIRFILT(_freqresponse)(FIRFILT()       _q,
                           float           _fc,
                           float complex * _H)
{
#if TC_COMPLEX==0
    int rc = liquid_freqrespf(_q->h, _q->h_len, _fc, _H);
#elif TC_COMPLEX==1
    int rc = liquid_freqrespcf(_q->h, _q->h_len, _fc, _H);
#else
#   error("invalid complex type for coefficients")
#endif

    // apply scaling
    *_H *= _q->scale;
    return rc;
}

// compute group delay in samples
//  _q      :   filter object
//  _fc     :   frequency
float FIRFILT(_groupdelay)(FIRFILT() _q,
                           float     _fc)
{
    // copy coefficients
    float h[_q->h_len];
    unsigned int i;
    for (i=0; i<_q->h_len; i++)
        h[i] = crealf(_q->h[i]);

    return fir_group_delay(h, _q->h_len, _fc);
}

