/*
 * Copyright (c) 2007 - 2026 Joseph Gaeddert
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
// iirfilt : Infinite impulse response filter
//
// References:
//  [Pintelon:1990] Rik Pintelon and Johan Schoukens, "Real-Time
//      Integration and Differentiation of Analog Signals by Means of
//      Digital Filtering," IEEE Transactions on Instrumentation and
//      Measurement, vol 39 no. 6, December 1990.
//

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

// defined:
//  IIRFILT()       name-mangling macro
//  TO              output type
//  TC              coefficients type
//  TI              input type
//  WINDOW()        window macro
//  DOTPROD()       dotprod macro
//  PRINTVAL()      print macro

// use structured dot product? 0:no, 1:yes
#define LIQUID_IIRFILT_USE_DOTPROD   (1)

// Compact contiguous second-order section (Direct Form II state + normalized coeffs)
typedef struct {
    TC b[3];    // normalized feed-forward coefficients
    TC a[3];    // normalized feed-back coefficients (a[0] = 1)
    TO v[2];    // Direct form II state: v[0] = v[n-1], v[1] = v[n-2]
} IIRFILT(_sos_s);

struct IIRFILT(_s) {
    TC * b;             // numerator (feed-forward coefficients)
    TC * a;             // denominator (feed-back coefficients)
    TI * v;             // internal filter state (buffer)
    unsigned int n;     // filter length (order+1)

    unsigned int nb;    // numerator length
    unsigned int na;    // denominator length

    // filter structure type
    enum {
        IIRFILT_TYPE_NORM=0,
        IIRFILT_TYPE_SOS
    } type;

#if LIQUID_IIRFILT_USE_DOTPROD
    DOTPROD() dpb;      // numerator dot product
    DOTPROD() dpa;      // denominator dot product
#endif

    // second-order sections
    IIRFILT(_sos_s) * sos;  // contiguous second-order sections
    unsigned int nsos;      // number of second-order sections

    TC scale;               // output scaling factor
};

// initialize internal objects/arrays
void IIRFILT(_init)(IIRFILT() _q)
{
    _q->b    = NULL;
    _q->a    = NULL;
    _q->v    = NULL;
    _q->sos  = NULL;
    _q->nsos = 0;
#if LIQUID_IIRFILT_USE_DOTPROD
    _q->dpb  = NULL;
    _q->dpa  = NULL;
#endif
}

// create iirfilt (infinite impulse response filter) object
//  _b      :   numerator, feed-forward coefficients [size: _nb x 1]
//  _nb     :   length of numerator
//  _a      :   denominator, feed-back coefficients [size: _na x 1]
//  _na     :   length of denominator
IIRFILT() IIRFILT(_create)(TC *         _b,
                           unsigned int _nb,
                           TC *         _a,
                           unsigned int _na)
{
    // validate input
    if (_nb == 0)
        return liquid_error_config("iirfilt_%s_create(), numerator length cannot be zero", EXTENSION_FULL);
    if (_na == 0)
        return liquid_error_config("iirfilt_%s_create(), denominator length cannot be zero", EXTENSION_FULL);

    // create structure and initialize
    IIRFILT() q = (IIRFILT()) malloc(sizeof(struct IIRFILT(_s)));
    IIRFILT(_init)(q);
    q->nb = _nb;
    q->na = _na;
    q->n = (q->na > q->nb) ? q->na : q->nb;
    q->type = IIRFILT_TYPE_NORM;

    // allocate memory for numerator, denominator
    q->a = (TC *) malloc((q->na)*sizeof(TC));
    q->b = (TC *) malloc((q->nb)*sizeof(TC));

    // normalize coefficients to _a[0]
    TC a0 = _a[0];

    unsigned int i;
#if 0
    // read values in reverse order
    for (i=0; i<q->nb; i++)
        q->b[i] = _b[q->nb - i - 1];

    for (i=0; i<q->na; i++)
        q->a[i] = _a[q->na - i - 1];
#else
    for (i=0; i<q->nb; i++)
        q->b[i] = _b[i] / a0;

    for (i=0; i<q->na; i++)
        q->a[i] = _a[i] / a0;
#endif

    // create buffer and initialize
    q->v = (TI *) malloc((q->n)*sizeof(TI));

#if LIQUID_IIRFILT_USE_DOTPROD
    q->dpa = DOTPROD(_create)(q->a+1, q->na-1);
    q->dpb = DOTPROD(_create)(q->b,   q->nb);
#endif

    // reset internal state
    IIRFILT(_reset)(q);
    
    // set scale and return
    IIRFILT(_set_scale)(q, 1);
    return q;
}

// create iirfilt (infinite impulse response filter) object based
// on second-order sections form
//  _B      :   numerator, feed-forward coefficients [size: _nsos x 3]
//  _A      :   denominator, feed-back coefficients  [size: _nsos x 3]
//  _nsos   :   number of second-order sections
//
// NOTE: The number of second-order sections can be computed from the
// filter's order, n, as such:
//   r = n % 2
//   L = (n-r)/2
//   nsos = L+r
IIRFILT() IIRFILT(_create_sos)(TC *         _B,
                               TC *         _A,
                               unsigned int _nsos)
{
    // validate input
    if (_nsos == 0)
        return liquid_error_config("iirfilt_%s_create_sos(), filter must have at least one 2nd-order section", EXTENSION_FULL);

    // create structure and initialize
    IIRFILT() q = (IIRFILT()) malloc(sizeof(struct IIRFILT(_s)));
    IIRFILT(_init)(q);
    q->type = IIRFILT_TYPE_SOS;
    q->nsos = _nsos;
    q->sos = (IIRFILT(_sos_s) *) malloc((q->nsos)*sizeof(IIRFILT(_sos_s)));
    q->n = _nsos * 2;

    // create coefficients array and copy over
    q->b = (TC *) malloc(3*(q->nsos)*sizeof(TC));
    q->a = (TC *) malloc(3*(q->nsos)*sizeof(TC));
    memmove(q->b, _B, 3*(q->nsos)*sizeof(TC));
    memmove(q->a, _A, 3*(q->nsos)*sizeof(TC));

    unsigned int i, k;
    for (i=0; i<q->nsos; i++) {
        TC a0 = q->a[3*i+0];
        for (k=0; k<3; k++) {
            q->sos[i].b[k] = q->b[3*i+k] / a0;
            q->sos[i].a[k] = q->a[3*i+k] / a0;
        }
        q->sos[i].v[0] = 0;
        q->sos[i].v[1] = 0;
    }

    // set scale and return
    IIRFILT(_set_scale)(q, 1);
    return q;
}

// create iirfilt (infinite impulse response filter) object based
// on prototype
//  _ftype      :   filter type (e.g. LIQUID_IIRDES_BUTTER)
//  _btype      :   band type (e.g. LIQUID_IIRDES_BANDPASS)
//  _format     :   coefficients format (e.g. LIQUID_IIRDES_SOS)
//  _order      :   filter order
//  _fc         :   low-pass prototype cut-off frequency
//  _f0         :   center frequency (band-pass, band-stop)
//  _ap         :   pass-band ripple in dB
//  _as         :   stop-band ripple in dB
IIRFILT() IIRFILT(_create_prototype)(liquid_iirdes_filtertype _ftype,
                                     liquid_iirdes_bandtype   _btype,
                                     liquid_iirdes_format     _format,
                                     unsigned int _order,
                                     float _fc,
                                     float _f0,
                                     float _ap,
                                     float _as)
{
    // derived values : compute filter length
    unsigned int N = _order; // effective order
    // filter order effectively doubles for band-pass, band-stop
    // filters due to doubling the number of poles and zeros as
    // a result of filter transformation
    if (_btype == LIQUID_IIRDES_BANDPASS ||
        _btype == LIQUID_IIRDES_BANDSTOP)
    {
        N *= 2;
    }
    unsigned int r = N%2;       // odd/even order
    unsigned int L = (N-r)/2;   // filter semi-length

    // allocate memory for filter coefficients
    unsigned int h_len = (_format == LIQUID_IIRDES_SOS) ? 3*(L+r) : N+1;
    float B[h_len];
    float A[h_len];

    // design filter (compute coefficients)
    if (liquid_iirdes(_ftype, _btype, _format, _order, _fc, _f0, _ap, _as, B, A) != LIQUID_OK)
        return liquid_error_config("iirfilt_%s_create_prototype(), could not design filter", EXTENSION_FULL);

    // move coefficients to type-specific arrays (e.g. float complex)
    TC Bc[h_len];
    TC Ac[h_len];
    unsigned int i;
    for (i=0; i<h_len; i++) {
        Bc[i] = B[i];
        Ac[i] = A[i];
    }

    // create filter object
    IIRFILT() q = NULL;
    if (_format == LIQUID_IIRDES_SOS)
        q = IIRFILT(_create_sos)(Bc, Ac, L+r);
    else
        q = IIRFILT(_create)(Bc, h_len, Ac, h_len);

    // return filter object
    return q;
}

// create simplified low-pass Butterworth IIR filter
//  _n      : filter order
//  _fc     : low-pass prototype cut-off frequency
IIRFILT() IIRFILT(_create_lowpass)(unsigned int _order, float _fc)
{
    return IIRFILT(_create_prototype)(LIQUID_IIRDES_BUTTER,
                                      LIQUID_IIRDES_LOWPASS,
                                      LIQUID_IIRDES_SOS,
                                      _order,
                                      _fc,
                                      0.0f,      // center
                                      0.1f,      // pass-band ripple
                                      60.0f);    // stop-band attenuation
}

// create 8th-order integrating filter
IIRFILT() IIRFILT(_create_integrator)()
{
    // 
    // integrator digital zeros/poles/gain, [Pintelon:1990] Table II
    //
    // zeros, digital, integrator
    float complex zdi[8] = {
        1.175839 * -1.0f,
        3.371020 * cexpf(_Complex_I * M_PI / 180.0f * -125.1125f),
        3.371020 * cexpf(_Complex_I * M_PI / 180.0f *  125.1125f),
        4.549710 * cexpf(_Complex_I * M_PI / 180.0f *  -80.96404f),
        4.549710 * cexpf(_Complex_I * M_PI / 180.0f *   80.96404f),
        5.223966 * cexpf(_Complex_I * M_PI / 180.0f *  -40.09347f),
        5.223966 * cexpf(_Complex_I * M_PI / 180.0f *   40.09347f),
        5.443743,};
    // poles, digital, integrator
    float complex pdi[8] = {
        0.5805235f * -1.0f,
        0.2332021f * cexpf(_Complex_I * M_PI / 180.0f * -114.0968f),
        0.2332021f * cexpf(_Complex_I * M_PI / 180.0f *  114.0968f),
        0.1814755f * cexpf(_Complex_I * M_PI / 180.0f *  -66.33969f),
        0.1814755f * cexpf(_Complex_I * M_PI / 180.0f *   66.33969f),
        0.1641457f * cexpf(_Complex_I * M_PI / 180.0f *  -21.89539f),
        0.1641457f * cexpf(_Complex_I * M_PI / 180.0f *   21.89539f),
        1.0f,};
    // gain, digital, integrator (slight adjustment added for proper gain)
    float complex kdi = -1.89213380759321e-05f / 0.9695401191711425781f;

    // second-order sections
    // allocate 12 values for 4 second-order sections each with
    // 2 roots (order 8), e.g. (1 + r0 z^-1)(1 + r1 z^-1)
    float Bi[12];
    float Ai[12];
    iirdes_dzpk2sosf(zdi, pdi, 8, kdi, Bi, Ai);

    // copy to type-specific array
    TC B[12];
    TC A[12];
    unsigned int i;
    for (i=0; i<12; i++) {
        B[i] = (TC) (Bi[i]);
        A[i] = (TC) (Ai[i]);
    }

    // create and return filter object
    return IIRFILT(_create_sos)(B,A,4);
}

// create 8th-order differentiation filter
IIRFILT() IIRFILT(_create_differentiator)()
{
    // 
    // differentiator digital zeros/poles/gain, [Pintelon:1990] Table IV
    //
    // zeros, digital, differentiator
    float complex zdd[8] = {
        1.702575f * -1.0f,
        5.877385f * cexpf(_Complex_I * M_PI / 180.0f * -221.4063f),
        5.877385f * cexpf(_Complex_I * M_PI / 180.0f *  221.4063f),
        4.197421f * cexpf(_Complex_I * M_PI / 180.0f * -144.5972f),
        4.197421f * cexpf(_Complex_I * M_PI / 180.0f *  144.5972f),
        5.350284f * cexpf(_Complex_I * M_PI / 180.0f *  -66.88802f),
        5.350284f * cexpf(_Complex_I * M_PI / 180.0f *   66.88802f),
        1.0f,};
    // poles, digital, differentiator
    float complex pdd[8] = {
        0.8476936f * -1.0f,
        0.2990781f * cexpf(_Complex_I * M_PI / 180.0f * -125.5188f),
        0.2990781f * cexpf(_Complex_I * M_PI / 180.0f *  125.5188f),
        0.2232427f * cexpf(_Complex_I * M_PI / 180.0f *  -81.52326f),
        0.2232427f * cexpf(_Complex_I * M_PI / 180.0f *   81.52326f),
        0.1958670f * cexpf(_Complex_I * M_PI / 180.0f *  -40.51510f),
        0.1958670f * cexpf(_Complex_I * M_PI / 180.0f *   40.51510f),
        0.1886088f,};
    // gain, digital, differentiator (slight adjustment added for proper gain)
    float complex kdd = 2.09049284907492e-05f / 1.033477783203125000f;

    // second-order sections
    // allocate 12 values for 4 second-order sections each with
    // 2 roots (order 8), e.g. (1 + r0 z^-1)(1 + r1 z^-1)
    float Bd[12];
    float Ad[12];
    iirdes_dzpk2sosf(zdd, pdd, 8, kdd, Bd, Ad);

    // copy to type-specific array
    TC B[12];
    TC A[12];
    unsigned int i;
    for (i=0; i<12; i++) {
        B[i] = (TC) (Bd[i]);
        A[i] = (TC) (Ad[i]);
    }

    // create and return filter object
    return IIRFILT(_create_sos)(B,A,4);
}

// create DC-blocking filter
//
//          1 -          z^-1
//  H(z) = ------------------
//          1 - (1-alpha)z^-1
IIRFILT() IIRFILT(_create_dc_blocker)(float _alpha)
{
    // validate input
    if (_alpha <= 0.0f)
        return liquid_error_config("iirfilt_%s_create_dc_blocker(), filter bandwidth must be greater than zero", EXTENSION_FULL);

    // compute DC-blocking filter coefficients
    float bf[2] = {1.0f, -1.0f  };
    float af[2] = {1.0f, -1.0f + _alpha};

    // convert to type-specific array
    TC b[2] = {(TC)bf[0], (TC)bf[1]};
    TC a[2] = {(TC)af[0], (TC)af[1]};
    IIRFILT() q = IIRFILT(_create)(b,2,a,2);

    // adjust scale so maintain consistent gain across the band
    IIRFILT(_set_scale)(q, sqrt(1-_alpha));
    return q;
}

// create phase-locked loop iirfilt object
//  _w      :   filter bandwidth
//  _zeta   :   damping factor (1/sqrt(2) suggested)
//  _K      :   loop gain (1000 suggested)
IIRFILT() IIRFILT(_create_pll)(float _w,
                               float _zeta,
                               float _K)
{
    // validate input
    if (_w <= 0.0f || _w >= 1.0f)
        return liquid_error_config("iirfilt_%s_create_pll(), bandwidth must be in (0,1)", EXTENSION_FULL);
    if (_zeta <= 0.0f || _zeta >= 1.0f)
        return liquid_error_config("iirfilt_%s_create_pll(), damping factor must be in (0,1)", EXTENSION_FULL);
    if (_K <= 0.0f)
        return liquid_error_config("iirfilt_%s_create_pll(), loop gain must be greater than zero", EXTENSION_FULL);

    // compute loop filter coefficients
    float bf[3];
    float af[3];
    iirdes_pll_active_lag(_w, _zeta, _K, bf, af);

    // copy to type-specific array
    TC b[3];
    TC a[3];
    b[0] = bf[0];   b[1] = bf[1];   b[2] = bf[2];
    a[0] = af[0];   a[1] = af[1];   a[2] = af[2];

    // create and return filter object
    return IIRFILT(_create_sos)(b,a,1);
}

// copy object
IIRFILT() IIRFILT(_copy)(IIRFILT() q_orig)
{
    // validate input
    if (q_orig == NULL)
        return liquid_error_config("iirfilt_%s_copy(), object cannot be NULL", EXTENSION_FULL);

    // create object, copy internal memory, overwrite with specific values
    IIRFILT() q_copy = (IIRFILT()) malloc(sizeof(struct IIRFILT(_s)));
    memmove(q_copy, q_orig, sizeof(struct IIRFILT(_s)));

    if (q_orig->type == IIRFILT_TYPE_NORM) {
        // allocate memory for numerator, denominator, buffer
        q_copy->a = (TC *) malloc((q_copy->na)*sizeof(TC));
        q_copy->b = (TC *) malloc((q_copy->nb)*sizeof(TC));
        q_copy->v = (TI *) malloc((q_copy->n )*sizeof(TI));

        // copy coefficients
        memmove(q_copy->a, q_orig->a, (q_copy->na)*sizeof(TC));
        memmove(q_copy->b, q_orig->b, (q_copy->nb)*sizeof(TC));
        memmove(q_copy->v, q_orig->v, (q_copy->n )*sizeof(TI));

#if LIQUID_IIRFILT_USE_DOTPROD
        // copy objects
        q_copy->dpa = DOTPROD(_copy)(q_orig->dpa);
        q_copy->dpb = DOTPROD(_copy)(q_orig->dpb);
#endif
    } else if (q_orig->type == IIRFILT_TYPE_SOS) {
        // create coefficients array and copy over
        q_copy->b = (TC *) malloc(3*(q_copy->nsos)*sizeof(TC));
        q_copy->a = (TC *) malloc(3*(q_copy->nsos)*sizeof(TC));
        memmove(q_copy->b, q_orig->b, 3*(q_copy->nsos)*sizeof(TC));
        memmove(q_copy->a, q_orig->a, 3*(q_copy->nsos)*sizeof(TC));

        // copy internal second-order sections
        q_copy->sos = (IIRFILT(_sos_s) *) malloc((q_copy->nsos)*sizeof(IIRFILT(_sos_s)));
        memmove(q_copy->sos, q_orig->sos, (q_copy->nsos)*sizeof(IIRFILT(_sos_s)));
    } else {
        return liquid_error_config("iirfilt_%s_copy(), invalid internal type", EXTENSION_FULL);
    }

    // return object
    return q_copy;
}

// destroy iirfilt object
int IIRFILT(_destroy)(IIRFILT() _q)
{
#if LIQUID_IIRFILT_USE_DOTPROD
    if (_q->dpa != NULL) DOTPROD(_destroy)(_q->dpa);
    if (_q->dpb != NULL) DOTPROD(_destroy)(_q->dpb);
#endif
    if (_q->b   != NULL) free(_q->b);
    if (_q->a   != NULL) free(_q->a);
    if (_q->v   != NULL) free(_q->v);
    if (_q->sos != NULL) free(_q->sos);

    // free main object memory
    free(_q);
    return LIQUID_OK;
}

// print iirfilt object internals
int IIRFILT(_print)(IIRFILT() _q)
{
    printf("<liquid.iirfilt_%s", EXTENSION_FULL);
    printf(", type=\"%s\"", _q->type == IIRFILT_TYPE_NORM ? "normal" : "sos");
    printf(", order=%u", _q->n-1);
    printf(">\n");

#if 0
    unsigned int i;
    if (_q->type == IIRFILT_TYPE_SOS) {
        for (i=0; i<_q->nsos; i++)
            IIRFILTSOS(_print)(_q->qsos[i]);
    } else {

        printf("  b :");
        for (i=0; i<_q->nb; i++)
            PRINTVAL_TC(_q->b[i],%12.8f);
        printf("\n");

        printf("  a :");
        for (i=0; i<_q->na; i++)
            PRINTVAL_TC(_q->a[i],%12.8f);
        printf("\n");
    }
#endif
    return LIQUID_OK;
}

// clear/reset iirfilt object internals
int IIRFILT(_reset)(IIRFILT() _q)
{
    unsigned int i;

    if (_q->type == IIRFILT_TYPE_SOS) {
        // clear second-order sections
        for (i=0; i<_q->nsos; i++) {
            _q->sos[i].v[0] = 0;
            _q->sos[i].v[1] = 0;
        }
    } else {
        // set internal buffer to zero
        for (i=0; i<_q->n; i++)
            _q->v[i] = 0;
    }
    return LIQUID_OK;
}

// set scale value to be applied to each output sample
int IIRFILT(_set_scale)(IIRFILT() _q, TC _scale)
{
    _q->scale = _scale;
    return LIQUID_OK;
}

// get output scaling for filter
int IIRFILT(_get_scale)(IIRFILT() _q, TC * _scale)
{
    *_scale = _q->scale;
    return LIQUID_OK;
}

// execute normal iir filter using traditional numerator/denominator
// form (not second-order sections form)
//  _q      :   iirfilt object
//  _x      :   input sample
//  _y      :   output sample
int IIRFILT(_execute_norm)(IIRFILT() _q,
                           TI        _x,
                           TO *      _y)
{
    // advance buffer
    memmove(_q->v+1, _q->v, (_q->n-1)*sizeof(*_q->v));

#if LIQUID_IIRFILT_USE_DOTPROD
    // compute new v
    TI v0;
    DOTPROD(_execute)(_q->dpa, _q->v+1, &v0);
    v0 = _x - v0;
    _q->v[0] = v0;

    // compute new y
    DOTPROD(_execute)(_q->dpb, _q->v, _y);
#else
    unsigned int i;

    // compute new v
    TI v0 = _x;
    for (i=1; i<_q->na; i++)
        v0 -= _q->a[i] * _q->v[i];
    _q->v[0] = v0;

    // compute new y
    TO y0 = 0;
    for (i=0; i<_q->nb; i++)
        y0 += _q->b[i] * _q->v[i];

    // set return value
    *_y = y0;
#endif
    // apply scaling
    *_y *= _q->scale;
    return LIQUID_OK;
}

// internal inline Direct Form II second-order sections cascade
static inline TO IIRFILT(_execute_sos_inline)(IIRFILT() _q,
                                              TI        _x)
{
    IIRFILT(_sos_s) * sos = _q->sos;
    unsigned int nsos = _q->nsos;
    TO t = _x;
    unsigned int i;
    for (i = 0; i < nsos; i++) {
        TO v1 = sos[i].v[0];
        TO v2 = sos[i].v[1];
        TO v0 = t - sos[i].a[1] * v1 - sos[i].a[2] * v2;
        t = sos[i].b[0] * v0 + sos[i].b[1] * v1 + sos[i].b[2] * v2;
        sos[i].v[1] = v1;
        sos[i].v[0] = v0;
    }
    return t * _q->scale;
}

#define LIQUID_SOS_DF2_F32(x_, b0_, b1_, b2_, a1_, a2_, d1_, d2_, y_) \
    do {                                                               \
        float w_ = ((x_) - (a1_) * (d1_)) - (a2_) * (d2_);            \
        (y_)     = ((b0_) * w_ + (b1_) * (d1_)) + (b2_) * (d2_);      \
        (d2_)    = (d1_);                                              \
        (d1_)    = w_;                                                 \
    } while (0)

#define LIQUID_SOS_DF2_GEN(x_, b0_, b1_, b2_, a1_, a2_, d1_, d2_, y_) \
    do {                                                               \
        TO w_ = (x_) - (a1_) * (d1_) - (a2_) * (d2_);                 \
        (y_)  = (b0_) * w_ + (b1_) * (d1_) + (b2_) * (d2_);           \
        (d2_) = (d1_);                                                 \
        (d1_) = w_;                                                    \
    } while (0)

// run a single SOS section over a contiguous block [0.._n)
static void IIRFILT(_sos_block_1)(IIRFILT(_sos_s) * _s,
                                  const TI *        _x,
                                  unsigned int      _n,
                                  TO *              _y,
                                  int               _apply_scale,
                                  TC                _scale)
{
#if TC_COMPLEX == 0 && TI_COMPLEX == 1
    float b0 = _s->b[0], b1 = _s->b[1], b2 = _s->b[2];
    float a1 = _s->a[1], a2 = _s->a[2];
    float v1r = crealf(_s->v[0]), v1i = cimagf(_s->v[0]);
    float v2r = crealf(_s->v[1]), v2i = cimagf(_s->v[1]);
    unsigned int i;
    for (i = 0; i < _n; i++) {
        float yr, yi;
        LIQUID_SOS_DF2_F32(crealf(_x[i]), b0, b1, b2, a1, a2, v1r, v2r, yr);
        LIQUID_SOS_DF2_F32(cimagf(_x[i]), b0, b1, b2, a1, a2, v1i, v2i, yi);
        if (_apply_scale) { yr *= _scale; yi *= _scale; }
        _y[i] = yr + _Complex_I * yi;
    }
    _s->v[0] = v1r + _Complex_I * v1i;
    _s->v[1] = v2r + _Complex_I * v2i;
#else
    TC b0 = _s->b[0], b1 = _s->b[1], b2 = _s->b[2];
    TC a1 = _s->a[1], a2 = _s->a[2];
    TO v1 = _s->v[0], v2 = _s->v[1];
    unsigned int i;
    for (i = 0; i < _n; i++) {
        TO y0;
        LIQUID_SOS_DF2_GEN(_x[i], b0, b1, b2, a1, a2, v1, v2, y0);
        _y[i] = _apply_scale ? (y0 * _scale) : y0;
    }
    _s->v[0] = v1;
    _s->v[1] = v2;
#endif
}

// run 2 cascaded SOS sections in wavefront order over [0.._n), _n >= 2
static void IIRFILT(_sos_block_2)(IIRFILT(_sos_s) * _s,
                                  const TI *        _x,
                                  unsigned int      _n,
                                  TO *              _y,
                                  int               _apply_scale,
                                  TC                _scale)
{
#if TC_COMPLEX == 0 && TI_COMPLEX == 1
    float b0_0 = _s[0].b[0], b1_0 = _s[0].b[1], b2_0 = _s[0].b[2], a1_0 = _s[0].a[1], a2_0 = _s[0].a[2];
    float b0_1 = _s[1].b[0], b1_1 = _s[1].b[1], b2_1 = _s[1].b[2], a1_1 = _s[1].a[1], a2_1 = _s[1].a[2];
    float d1_0r = crealf(_s[0].v[0]), d1_0i = cimagf(_s[0].v[0]);
    float d2_0r = crealf(_s[0].v[1]), d2_0i = cimagf(_s[0].v[1]);
    float d1_1r = crealf(_s[1].v[0]), d1_1i = cimagf(_s[1].v[0]);
    float d2_1r = crealf(_s[1].v[1]), d2_1i = cimagf(_s[1].v[1]);

    // prologue: section 0 on sample 0
    float t0r, t0i, yr, yi;
    LIQUID_SOS_DF2_F32(crealf(_x[0]), b0_0, b1_0, b2_0, a1_0, a2_0, d1_0r, d2_0r, t0r);
    LIQUID_SOS_DF2_F32(cimagf(_x[0]), b0_0, b1_0, b2_0, a1_0, a2_0, d1_0i, d2_0i, t0i);

    unsigned int i;
    for (i = 1; i < _n; i++) {
        float xr = crealf(_x[i]), xi = cimagf(_x[i]);
        float w0r  = (xr  - a1_0 * d1_0r) - a2_0 * d2_0r;
        float w0i  = (xi  - a1_0 * d1_0i) - a2_0 * d2_0i;
        float w1r  = (t0r - a1_1 * d1_1r) - a2_1 * d2_1r;
        float w1i  = (t0i - a1_1 * d1_1i) - a2_1 * d2_1i;
        float nt0r = (b0_0 * w0r + b1_0 * d1_0r) + b2_0 * d2_0r;
        float nt0i = (b0_0 * w0i + b1_0 * d1_0i) + b2_0 * d2_0i;
        yr         = (b0_1 * w1r + b1_1 * d1_1r) + b2_1 * d2_1r;
        yi         = (b0_1 * w1i + b1_1 * d1_1i) + b2_1 * d2_1i;
        d2_0r = d1_0r; d1_0r = w0r; d2_0i = d1_0i; d1_0i = w0i;
        d2_1r = d1_1r; d1_1r = w1r; d2_1i = d1_1i; d1_1i = w1i;
        t0r = nt0r; t0i = nt0i;
        if (_apply_scale) { yr *= _scale; yi *= _scale; }
        _y[i - 1] = yr + _Complex_I * yi;
    }

    // epilogue: section 1 on sample n - 1
    LIQUID_SOS_DF2_F32(t0r, b0_1, b1_1, b2_1, a1_1, a2_1, d1_1r, d2_1r, yr);
    LIQUID_SOS_DF2_F32(t0i, b0_1, b1_1, b2_1, a1_1, a2_1, d1_1i, d2_1i, yi);
    if (_apply_scale) { yr *= _scale; yi *= _scale; }
    _y[_n - 1] = yr + _Complex_I * yi;

    _s[0].v[0] = d1_0r + _Complex_I * d1_0i; _s[0].v[1] = d2_0r + _Complex_I * d2_0i;
    _s[1].v[0] = d1_1r + _Complex_I * d1_1i; _s[1].v[1] = d2_1r + _Complex_I * d2_1i;
#else
    TC b0_0 = _s[0].b[0], b1_0 = _s[0].b[1], b2_0 = _s[0].b[2], a1_0 = _s[0].a[1], a2_0 = _s[0].a[2];
    TC b0_1 = _s[1].b[0], b1_1 = _s[1].b[1], b2_1 = _s[1].b[2], a1_1 = _s[1].a[1], a2_1 = _s[1].a[2];
    TO d1_0 = _s[0].v[0], d2_0 = _s[0].v[1];
    TO d1_1 = _s[1].v[0], d2_1 = _s[1].v[1];
    TO t0, y0;

    // prologue: section 0 on sample 0
    LIQUID_SOS_DF2_GEN(_x[0], b0_0, b1_0, b2_0, a1_0, a2_0, d1_0, d2_0, t0);

    // steady-state 2-section wavefront
    unsigned int i;
    for (i = 1; i < _n; i++) {
        TO nw0 = _x[i] - a1_0 * d1_0 - a2_0 * d2_0;
        TO nw1 = t0    - a1_1 * d1_1 - a2_1 * d2_1;
        TO nt0 = b0_0 * nw0 + b1_0 * d1_0 + b2_0 * d2_0;
        y0     = b0_1 * nw1 + b1_1 * d1_1 + b2_1 * d2_1;
        d2_0 = d1_0; d1_0 = nw0;
        d2_1 = d1_1; d1_1 = nw1;
        t0 = nt0;
        _y[i - 1] = _apply_scale ? (y0 * _scale) : y0;
    }

    // epilogue: section 1 on sample n - 1
    LIQUID_SOS_DF2_GEN(t0, b0_1, b1_1, b2_1, a1_1, a2_1, d1_1, d2_1, y0);
    _y[_n - 1] = _apply_scale ? (y0 * _scale) : y0;

    _s[0].v[0] = d1_0; _s[0].v[1] = d2_0;
    _s[1].v[0] = d1_1; _s[1].v[1] = d2_1;
#endif
}

// run 4 cascaded SOS sections in wavefront order over [0.._n), _n >= 4
static void IIRFILT(_sos_block_4)(IIRFILT(_sos_s) * _s,
                                  const TI *        _x,
                                  unsigned int      _n,
                                  TO *              _y,
                                  int               _apply_scale,
                                  TC                _scale)
{
#if TC_COMPLEX == 0 && TI_COMPLEX == 1
    float b0_0 = _s[0].b[0], b1_0 = _s[0].b[1], b2_0 = _s[0].b[2], a1_0 = _s[0].a[1], a2_0 = _s[0].a[2];
    float b0_1 = _s[1].b[0], b1_1 = _s[1].b[1], b2_1 = _s[1].b[2], a1_1 = _s[1].a[1], a2_1 = _s[1].a[2];
    float b0_2 = _s[2].b[0], b1_2 = _s[2].b[1], b2_2 = _s[2].b[2], a1_2 = _s[2].a[1], a2_2 = _s[2].a[2];
    float b0_3 = _s[3].b[0], b1_3 = _s[3].b[1], b2_3 = _s[3].b[2], a1_3 = _s[3].a[1], a2_3 = _s[3].a[2];

    float d1_0r = crealf(_s[0].v[0]), d1_0i = cimagf(_s[0].v[0]), d2_0r = crealf(_s[0].v[1]), d2_0i = cimagf(_s[0].v[1]);
    float d1_1r = crealf(_s[1].v[0]), d1_1i = cimagf(_s[1].v[0]), d2_1r = crealf(_s[1].v[1]), d2_1i = cimagf(_s[1].v[1]);
    float d1_2r = crealf(_s[2].v[0]), d1_2i = cimagf(_s[2].v[0]), d2_2r = crealf(_s[2].v[1]), d2_2i = cimagf(_s[2].v[1]);
    float d1_3r = crealf(_s[3].v[0]), d1_3i = cimagf(_s[3].v[0]), d2_3r = crealf(_s[3].v[1]), d2_3i = cimagf(_s[3].v[1]);

    float t0r, t0i, t1r, t1i, t2r, t2i, yr, yi;

    // prologue: fill 4-section pipeline across samples 0, 1, 2
    LIQUID_SOS_DF2_F32(crealf(_x[0]), b0_0, b1_0, b2_0, a1_0, a2_0, d1_0r, d2_0r, t0r);
    LIQUID_SOS_DF2_F32(cimagf(_x[0]), b0_0, b1_0, b2_0, a1_0, a2_0, d1_0i, d2_0i, t0i);

    LIQUID_SOS_DF2_F32(t0r,           b0_1, b1_1, b2_1, a1_1, a2_1, d1_1r, d2_1r, t1r);
    LIQUID_SOS_DF2_F32(t0i,           b0_1, b1_1, b2_1, a1_1, a2_1, d1_1i, d2_1i, t1i);
    LIQUID_SOS_DF2_F32(crealf(_x[1]), b0_0, b1_0, b2_0, a1_0, a2_0, d1_0r, d2_0r, t0r);
    LIQUID_SOS_DF2_F32(cimagf(_x[1]), b0_0, b1_0, b2_0, a1_0, a2_0, d1_0i, d2_0i, t0i);

    LIQUID_SOS_DF2_F32(t1r,           b0_2, b1_2, b2_2, a1_2, a2_2, d1_2r, d2_2r, t2r);
    LIQUID_SOS_DF2_F32(t1i,           b0_2, b1_2, b2_2, a1_2, a2_2, d1_2i, d2_2i, t2i);
    LIQUID_SOS_DF2_F32(t0r,           b0_1, b1_1, b2_1, a1_1, a2_1, d1_1r, d2_1r, t1r);
    LIQUID_SOS_DF2_F32(t0i,           b0_1, b1_1, b2_1, a1_1, a2_1, d1_1i, d2_1i, t1i);
    LIQUID_SOS_DF2_F32(crealf(_x[2]), b0_0, b1_0, b2_0, a1_0, a2_0, d1_0r, d2_0r, t0r);
    LIQUID_SOS_DF2_F32(cimagf(_x[2]), b0_0, b1_0, b2_0, a1_0, a2_0, d1_0i, d2_0i, t0i);

    // steady-state 4-section wavefront (8 independent f32 DF2 lanes)
    unsigned int i;
    for (i = 3; i < _n; i++) {
        float xr = crealf(_x[i]), xi = cimagf(_x[i]);
        float w0r = (xr  - a1_0 * d1_0r) - a2_0 * d2_0r;
        float w0i = (xi  - a1_0 * d1_0i) - a2_0 * d2_0i;
        float w1r = (t0r - a1_1 * d1_1r) - a2_1 * d2_1r;
        float w1i = (t0i - a1_1 * d1_1i) - a2_1 * d2_1i;
        float w2r = (t1r - a1_2 * d1_2r) - a2_2 * d2_2r;
        float w2i = (t1i - a1_2 * d1_2i) - a2_2 * d2_2i;
        float w3r = (t2r - a1_3 * d1_3r) - a2_3 * d2_3r;
        float w3i = (t2i - a1_3 * d1_3i) - a2_3 * d2_3i;

        float nt0r = (b0_0 * w0r + b1_0 * d1_0r) + b2_0 * d2_0r;
        float nt0i = (b0_0 * w0i + b1_0 * d1_0i) + b2_0 * d2_0i;
        float nt1r = (b0_1 * w1r + b1_1 * d1_1r) + b2_1 * d2_1r;
        float nt1i = (b0_1 * w1i + b1_1 * d1_1i) + b2_1 * d2_1i;
        float nt2r = (b0_2 * w2r + b1_2 * d1_2r) + b2_2 * d2_2r;
        float nt2i = (b0_2 * w2i + b1_2 * d1_2i) + b2_2 * d2_2i;
        yr         = (b0_3 * w3r + b1_3 * d1_3r) + b2_3 * d2_3r;
        yi         = (b0_3 * w3i + b1_3 * d1_3i) + b2_3 * d2_3i;

        d2_0r = d1_0r; d1_0r = w0r; d2_0i = d1_0i; d1_0i = w0i;
        d2_1r = d1_1r; d1_1r = w1r; d2_1i = d1_1i; d1_1i = w1i;
        d2_2r = d1_2r; d1_2r = w2r; d2_2i = d1_2i; d1_2i = w2i;
        d2_3r = d1_3r; d1_3r = w3r; d2_3i = d1_3i; d1_3i = w3i;

        t0r = nt0r; t0i = nt0i;
        t1r = nt1r; t1i = nt1i;
        t2r = nt2r; t2i = nt2i;
        if (_apply_scale) { yr *= _scale; yi *= _scale; }
        _y[i - 3] = yr + _Complex_I * yi;
    }

    // epilogue: drain 4-section pipeline for outputs n - 3, n - 2, n - 1
    LIQUID_SOS_DF2_F32(t2r, b0_3, b1_3, b2_3, a1_3, a2_3, d1_3r, d2_3r, yr);
    LIQUID_SOS_DF2_F32(t2i, b0_3, b1_3, b2_3, a1_3, a2_3, d1_3i, d2_3i, yi);
    if (_apply_scale) { yr *= _scale; yi *= _scale; }
    _y[_n - 3] = yr + _Complex_I * yi;
    LIQUID_SOS_DF2_F32(t1r, b0_2, b1_2, b2_2, a1_2, a2_2, d1_2r, d2_2r, t2r);
    LIQUID_SOS_DF2_F32(t1i, b0_2, b1_2, b2_2, a1_2, a2_2, d1_2i, d2_2i, t2i);
    LIQUID_SOS_DF2_F32(t0r, b0_1, b1_1, b2_1, a1_1, a2_1, d1_1r, d2_1r, t1r);
    LIQUID_SOS_DF2_F32(t0i, b0_1, b1_1, b2_1, a1_1, a2_1, d1_1i, d2_1i, t1i);

    LIQUID_SOS_DF2_F32(t2r, b0_3, b1_3, b2_3, a1_3, a2_3, d1_3r, d2_3r, yr);
    LIQUID_SOS_DF2_F32(t2i, b0_3, b1_3, b2_3, a1_3, a2_3, d1_3i, d2_3i, yi);
    if (_apply_scale) { yr *= _scale; yi *= _scale; }
    _y[_n - 2] = yr + _Complex_I * yi;
    LIQUID_SOS_DF2_F32(t1r, b0_2, b1_2, b2_2, a1_2, a2_2, d1_2r, d2_2r, t2r);
    LIQUID_SOS_DF2_F32(t1i, b0_2, b1_2, b2_2, a1_2, a2_2, d1_2i, d2_2i, t2i);

    LIQUID_SOS_DF2_F32(t2r, b0_3, b1_3, b2_3, a1_3, a2_3, d1_3r, d2_3r, yr);
    LIQUID_SOS_DF2_F32(t2i, b0_3, b1_3, b2_3, a1_3, a2_3, d1_3i, d2_3i, yi);
    if (_apply_scale) { yr *= _scale; yi *= _scale; }
    _y[_n - 1] = yr + _Complex_I * yi;

    _s[0].v[0] = d1_0r + _Complex_I * d1_0i; _s[0].v[1] = d2_0r + _Complex_I * d2_0i;
    _s[1].v[0] = d1_1r + _Complex_I * d1_1i; _s[1].v[1] = d2_1r + _Complex_I * d2_1i;
    _s[2].v[0] = d1_2r + _Complex_I * d1_2i; _s[2].v[1] = d2_2r + _Complex_I * d2_2i;
    _s[3].v[0] = d1_3r + _Complex_I * d1_3i; _s[3].v[1] = d2_3r + _Complex_I * d2_3i;
#else
    TC b0_0 = _s[0].b[0], b1_0 = _s[0].b[1], b2_0 = _s[0].b[2], a1_0 = _s[0].a[1], a2_0 = _s[0].a[2];
    TC b0_1 = _s[1].b[0], b1_1 = _s[1].b[1], b2_1 = _s[1].b[2], a1_1 = _s[1].a[1], a2_1 = _s[1].a[2];
    TC b0_2 = _s[2].b[0], b1_2 = _s[2].b[1], b2_2 = _s[2].b[2], a1_2 = _s[2].a[1], a2_2 = _s[2].a[2];
    TC b0_3 = _s[3].b[0], b1_3 = _s[3].b[1], b2_3 = _s[3].b[2], a1_3 = _s[3].a[1], a2_3 = _s[3].a[2];

    TO d1_0 = _s[0].v[0], d2_0 = _s[0].v[1];
    TO d1_1 = _s[1].v[0], d2_1 = _s[1].v[1];
    TO d1_2 = _s[2].v[0], d2_2 = _s[2].v[1];
    TO d1_3 = _s[3].v[0], d2_3 = _s[3].v[1];

    TO t0, t1, t2, y0;

    // prologue: fill 4-section pipeline across samples 0, 1, 2
    LIQUID_SOS_DF2_GEN(_x[0], b0_0, b1_0, b2_0, a1_0, a2_0, d1_0, d2_0, t0);

    LIQUID_SOS_DF2_GEN(t0,    b0_1, b1_1, b2_1, a1_1, a2_1, d1_1, d2_1, t1);
    LIQUID_SOS_DF2_GEN(_x[1], b0_0, b1_0, b2_0, a1_0, a2_0, d1_0, d2_0, t0);

    LIQUID_SOS_DF2_GEN(t1,    b0_2, b1_2, b2_2, a1_2, a2_2, d1_2, d2_2, t2);
    LIQUID_SOS_DF2_GEN(t0,    b0_1, b1_1, b2_1, a1_1, a2_1, d1_1, d2_1, t1);
    LIQUID_SOS_DF2_GEN(_x[2], b0_0, b1_0, b2_0, a1_0, a2_0, d1_0, d2_0, t0);

    // steady-state 4-section wavefront (all 4 sections independent per step)
    unsigned int i;
    for (i = 3; i < _n; i++) {
        TO w0  = _x[i] - a1_0 * d1_0 - a2_0 * d2_0;
        TO w1  = t0    - a1_1 * d1_1 - a2_1 * d2_1;
        TO w2  = t1    - a1_2 * d1_2 - a2_2 * d2_2;
        TO w3  = t2    - a1_3 * d1_3 - a2_3 * d2_3;
        TO nt0 = b0_0 * w0 + b1_0 * d1_0 + b2_0 * d2_0;
        TO nt1 = b0_1 * w1 + b1_1 * d1_1 + b2_1 * d2_1;
        TO nt2 = b0_2 * w2 + b1_2 * d1_2 + b2_2 * d2_2;
        y0     = b0_3 * w3 + b1_3 * d1_3 + b2_3 * d2_3;
        d2_0 = d1_0; d1_0 = w0;
        d2_1 = d1_1; d1_1 = w1;
        d2_2 = d1_2; d1_2 = w2;
        d2_3 = d1_3; d1_3 = w3;
        t0 = nt0; t1 = nt1; t2 = nt2;
        _y[i - 3] = _apply_scale ? (y0 * _scale) : y0;
    }

    // epilogue: drain 4-section pipeline for outputs n - 3, n - 2, n - 1
    LIQUID_SOS_DF2_GEN(t2, b0_3, b1_3, b2_3, a1_3, a2_3, d1_3, d2_3, y0);
    _y[_n - 3] = _apply_scale ? (y0 * _scale) : y0;
    LIQUID_SOS_DF2_GEN(t1, b0_2, b1_2, b2_2, a1_2, a2_2, d1_2, d2_2, t2);
    LIQUID_SOS_DF2_GEN(t0, b0_1, b1_1, b2_1, a1_1, a2_1, d1_1, d2_1, t1);

    LIQUID_SOS_DF2_GEN(t2, b0_3, b1_3, b2_3, a1_3, a2_3, d1_3, d2_3, y0);
    _y[_n - 2] = _apply_scale ? (y0 * _scale) : y0;
    LIQUID_SOS_DF2_GEN(t1, b0_2, b1_2, b2_2, a1_2, a2_2, d1_2, d2_2, t2);

    LIQUID_SOS_DF2_GEN(t2, b0_3, b1_3, b2_3, a1_3, a2_3, d1_3, d2_3, y0);
    _y[_n - 1] = _apply_scale ? (y0 * _scale) : y0;

    _s[0].v[0] = d1_0; _s[0].v[1] = d2_0;
    _s[1].v[0] = d1_1; _s[1].v[1] = d2_1;
    _s[2].v[0] = d1_2; _s[2].v[1] = d2_2;
    _s[3].v[0] = d1_3; _s[3].v[1] = d2_3;
#endif
}

#undef LIQUID_SOS_DF2_F32
#undef LIQUID_SOS_DF2_GEN

// execute iir filter using second-order sections form
//  _q      :   iirfilt object
//  _x      :   input sample
//  _y      :   output sample
int IIRFILT(_execute_sos)(IIRFILT() _q,
                          TI        _x,
                          TO *      _y)
{
    *_y = IIRFILT(_execute_sos_inline)(_q, _x);
    return LIQUID_OK;
}

// execute iir filter, switching to type-specific function
//  _q      :   iirfilt object
//  _x      :   input sample
//  _y      :   output sample
int IIRFILT(_execute)(IIRFILT() _q,
                      TI        _x,
                      TO *      _y)
{
    if (_q->type == IIRFILT_TYPE_SOS) {
        *_y = IIRFILT(_execute_sos_inline)(_q, _x);
        return LIQUID_OK;
    } else if (_q->type == IIRFILT_TYPE_NORM) {
        return IIRFILT(_execute_norm)(_q,_x,_y);
    }
    return liquid_error(LIQUID_EINT,"iirfilt_%s_execute(), invalid internal type", EXTENSION_FULL);
}

// execute the filter on a block of input samples; the
// input and output buffers may be the same
//  _q      : filter object
//  _x      : pointer to input array [size: _n x 1]
//  _n      : number of input, output samples
//  _y      : pointer to output array [size: _n x 1]
int IIRFILT(_execute_block)(IIRFILT()    _q,
                            TI *         _x,
                            unsigned int _n,
                            TO *         _y)
{
    if (_n == 0)
        return LIQUID_OK;

    if (_q->type == IIRFILT_TYPE_SOS) {
        // Forward-overlap (_x < _y < _x + _n) must preserve sample-by-sample aliasing order.
        if (_y != _x &&
            (uintptr_t)_y > (uintptr_t)_x &&
            (uintptr_t)_y < (uintptr_t)(_x + _n))
        {
            unsigned int i;
            for (i = 0; i < _n; i++)
                _y[i] = IIRFILT(_execute_sos_inline)(_q, _x[i]);
            return LIQUID_OK;
        }

        unsigned int nsos = _q->nsos;
        TC scale = _q->scale;
        unsigned int chunk_len = 512;
        unsigned int off;
        for (off = 0; off < _n; off += chunk_len) {
            unsigned int m = (_n - off < chunk_len) ? (_n - off) : chunk_len;
            const TI * src = _x + off;
            TO * dst = _y + off;
            unsigned int s = 0;
            if (m >= 4) {
                while (s + 4 <= nsos) {
                    int last = (s + 4 == nsos);
                    IIRFILT(_sos_block_4)(&_q->sos[s], (s == 0) ? src : dst, m, dst, last, scale);
                    s += 4;
                }
            }
            if (m >= 2) {
                while (s + 2 <= nsos) {
                    int last = (s + 2 == nsos);
                    IIRFILT(_sos_block_2)(&_q->sos[s], (s == 0) ? src : dst, m, dst, last, scale);
                    s += 2;
                }
            }
            while (s < nsos) {
                int last = (s + 1 == nsos);
                IIRFILT(_sos_block_1)(&_q->sos[s], (s == 0) ? src : dst, m, dst, last, scale);
                s += 1;
            }
        }
        return LIQUID_OK;
    }

    unsigned int i;
    for (i=0; i<_n; i++) {
        // compute output sample
        IIRFILT(_execute_norm)(_q, _x[i], &_y[i]);
    }
    return LIQUID_OK;
}


// get filter length (order + 1)
unsigned int IIRFILT(_get_length)(IIRFILT() _q)
{
    return _q->n;
}

// compute complex frequency response
//  _q      :   filter object
//  _fc     :   frequency
//  _H      :   output frequency response
int IIRFILT(_freqresponse)(IIRFILT()       _q,
                           float           _fc,
                           float complex * _H)
{
    unsigned int i;
    float complex H = 0.0f;

    if (_q->type == IIRFILT_TYPE_NORM) {
        // 
        float complex Ha = 0.0f;
        float complex Hb = 0.0f;

        for (i=0; i<_q->nb; i++)
            Hb += _q->b[i] * cexpf(_Complex_I*2*M_PI*_fc*i);

        for (i=0; i<_q->na; i++)
            Ha += _q->a[i] * cexpf(_Complex_I*2*M_PI*_fc*i);

        // TODO : check to see if we need to take conjugate
        H = Hb / Ha;
    } else {

        H = 1.0f;

        // compute 3-point DFT for each second-order section
        for (i=0; i<_q->nsos; i++) {
            float complex Hb =  _q->b[3*i+0] * cexpf(_Complex_I*2*M_PI*_fc*0) +
                                _q->b[3*i+1] * cexpf(_Complex_I*2*M_PI*_fc*1) +
                                _q->b[3*i+2] * cexpf(_Complex_I*2*M_PI*_fc*2);

            float complex Ha =  _q->a[3*i+0] * cexpf(_Complex_I*2*M_PI*_fc*0) +
                                _q->a[3*i+1] * cexpf(_Complex_I*2*M_PI*_fc*1) +
                                _q->a[3*i+2] * cexpf(_Complex_I*2*M_PI*_fc*2);

            // TODO : check to see if we need to take conjugate
            H *= Hb / Ha;
        }
    }

    // set return value
    *_H = H * _q->scale;
    return LIQUID_OK;
}

// Compute power spectral density response of filter object in dB
float IIRFILT(_get_psd)(IIRFILT() _q, float _fc)
{
    float complex H;
    IIRFILT(_freqresponse)(_q, _fc, &H);
    return 10*log10f( crealf(H * conjf(H)) );
}

// compute group delay in samples
//  _q      :   filter object
//  _fc     :   frequency
float IIRFILT(_groupdelay)(IIRFILT() _q,
                           float     _fc)
{
    float groupdelay = 0;
    unsigned int i;

    if (_q->type == IIRFILT_TYPE_NORM) {
        // compute group delay from regular transfer function form

        // copy coefficients
        float b[_q->nb];
        float a[_q->na];
        for (i=0; i<_q->nb; i++) b[i] = crealf(_q->b[i]);
        for (i=0; i<_q->na; i++) a[i] = crealf(_q->a[i]);
        groupdelay = iir_group_delay(b, _q->nb, a, _q->na, _fc);
    } else {
        // accumulate group delay from second-order sections
        for (i=0; i<_q->nsos; i++) {
            float b[3];
            float a[3];
            unsigned int k;
            for (k=0; k<3; k++) {
                b[k] = crealf(_q->sos[i].b[k]);
                a[k] = crealf(_q->sos[i].a[k]);
            }
            groupdelay += (float)(iir_group_delay(b, 3, a, 3, _fc) + 2.0) - 2;
        }
    }

    return groupdelay;
}

