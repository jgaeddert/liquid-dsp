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

#include "liquid.autotest.h"
#include "liquid.internal.h"

LIQUID_AUTOTEST(iirfilt_integrator,"IIR integrator, ramp response","filter,iirfilt",0.1)
{
    // options
    unsigned int num_ones    = 10;
    unsigned int num_samples = 40;

    // allocate memory for data arrays
    float buf_0[num_samples]; // filter input
    float buf_1[num_samples]; // filter output

    // generate input signal
    unsigned int i;
    for (i=0; i<num_samples; i++)
        buf_0[i] = i < num_ones ? 1 : 0;

    // create integrator and run on sample data
    iirfilt_rrrf q = iirfilt_rrrf_create_integrator();
    iirfilt_rrrf_execute_block(q, buf_0, num_samples, buf_1);
    iirfilt_rrrf_destroy(q);

    //for (i=0; i<num_samples; i++)
    //    printf("[%3u] %20.17f\n", i, buf_1[i]);

    // check that last value matches expected
    LIQUID_CHECK_DELTA(buf_1[num_samples-1], num_ones, 0.01f);
}

LIQUID_AUTOTEST(iirfilt_differentiator,"IIR differentiator, ramp response","filter,iirfilt",0.1)
{
    // options
    unsigned int num_samples = 400;

    // allocate memory for data arrays
    float buf_0[num_samples]; // filter input
    float buf_1[num_samples]; // filter output

    // generate input signal
    unsigned int i;
    for (i=0; i<num_samples; i++)
        buf_0[i] = i;

    // create differentiator and run on sample data
    iirfilt_rrrf q = iirfilt_rrrf_create_differentiator();
    iirfilt_rrrf_execute_block(q, buf_0, num_samples, buf_1);
    iirfilt_rrrf_destroy(q);

    //for (i=0; i<num_samples; i++)
    //    printf("[%3u] %20.17f\n", i, buf_1[i]);

    // check that derivative is equal to 1
    LIQUID_CHECK_DELTA(buf_1[num_samples-1], 1.0f, 0.01f);
}

LIQUID_AUTOTEST(iirfilt_dcblock,"IIR DC blocker, spectral response","filter,iirfilt",0.1)
{
    // options
    unsigned int n    = 400000; // number of output samples to analyze
    float        alpha= 0.2f;   // forgetting factor
    unsigned int nfft = 1200;   // number of bins in transform
    float        tol  = 1.0f;   // error tolerance [dB]

    // create base object
    iirfilt_crcf filter = iirfilt_crcf_create_dc_blocker(alpha);

    // create and configure objects
    spgramcf q = spgramcf_create(nfft, LIQUID_WINDOW_HANN, nfft/2, nfft/4);

    // start running input through filter
    float complex x, y;
    unsigned int i;
    for (i=0; i<n; i++) {
        // generate noise input
        x = (randnf() + _Complex_I*randnf())*M_SQRT1_2;

        // apply filter
        iirfilt_crcf_execute(filter, x, &y);

        // run samples through the spgram object
        spgramcf_push(q, y);
    }

    // verify result
    float psd[nfft];
    spgramcf_get_psd(q, psd);
    autotest_psd_s regions[] = {
        {.fmin=-0.500f, .fmax=-0.200f, .pmin=-tol, .pmax=+tol, .test_lo=1, .test_hi=1},
        {.fmin=-0.002f, .fmax=+0.002f, .pmin=-tol, .pmax=-20,  .test_lo=0, .test_hi=1},
        {.fmin=+0.200f, .fmax=+0.500f, .pmin=-tol, .pmax=+tol, .test_lo=1, .test_hi=1},
    };
    liquid_autotest_validate_spectrum(__q__, psd, nfft, regions, 3,
        "autotest/logs/iirfilt_dcblock.m");

    // destroy objects
    spgramcf_destroy(q);
    iirfilt_crcf_destroy(filter);
}

void testbench_iirfilt_copy(liquid_autotest __q__,
                            liquid_iirdes_format _format)
{
    // create base object
    iirfilt_crcf q0 = iirfilt_crcf_create_prototype(
        LIQUID_IIRDES_ELLIP, LIQUID_IIRDES_LOWPASS, _format,
        9,0.2f,0.0f,0.1f,60.0f);

    // start running input through filter
    unsigned int i, num_samples = 80;
    float complex y0, y1;
    for (i=0; i<num_samples; i++) {
        float complex v = randnf() + _Complex_I*randnf();
        iirfilt_crcf_execute(q0, v, &y0);
    }

    // copy filter
    iirfilt_crcf q1 = iirfilt_crcf_copy(q0);

    // continue running through both filters
    for (i=0; i<num_samples; i++) {
        float complex v = randnf() + _Complex_I*randnf();
        iirfilt_crcf_execute(q0, v, &y0);
        iirfilt_crcf_execute(q1, v, &y1);

        // compare result
        LIQUID_CHECK(y0 ==  y1);
    }

    // destroy filter objects
    iirfilt_crcf_destroy(q0);
    iirfilt_crcf_destroy(q1);
}

LIQUID_AUTOTEST(iirfilt_copy_tf ,"IIR filter copy, transfer function form","filter,iirfilt",0.1) { testbench_iirfilt_copy(__q__, LIQUID_IIRDES_TF ); }
LIQUID_AUTOTEST(iirfilt_copy_sos,"IIR filter copy, second-order sections form","filter,iirfilt",0.1) { testbench_iirfilt_copy(__q__, LIQUID_IIRDES_SOS); }

LIQUID_AUTOTEST(iirfilt_config,"test errors and invalid configuration", "filter,iirfilt", 0.1)
{
    _liquid_error_downgrade_enable();
    // test copying/creating invalid objects
    LIQUID_CHECK(NULL == iirfilt_crcf_copy(NULL) );
    LIQUID_CHECK(NULL == iirfilt_crcf_create(NULL, 0, NULL, 5) ); // nb is 0
    LIQUID_CHECK(NULL == iirfilt_crcf_create(NULL, 5, NULL, 0) ); // nb is 0
    LIQUID_CHECK(NULL == iirfilt_crcf_create_sos(NULL, NULL, 0) ); // nsos is 0
    LIQUID_CHECK(NULL == iirfilt_crcf_create_prototype(LIQUID_IIRDES_BUTTER,LIQUID_IIRDES_LOWPASS,LIQUID_IIRDES_SOS,0,0,0,0,0) );

    // create valid object
    iirfilt_crcf filter = iirfilt_crcf_create_lowpass(7, 0.1f);
    LIQUID_CHECK( LIQUID_OK ==  iirfilt_crcf_print(filter) );

    // check properties
    LIQUID_CHECK( LIQUID_OK == iirfilt_crcf_set_scale(filter, 7.22f) );
    float scale;
    LIQUID_CHECK( LIQUID_OK == iirfilt_crcf_get_scale(filter, &scale) );
    LIQUID_CHECK( scale == 7.22f );
    LIQUID_CHECK( (7+1) == iirfilt_crcf_get_length(filter) );

    // destroy object
    iirfilt_crcf_destroy(filter);
    _liquid_error_downgrade_disable();
}

LIQUID_AUTOTEST(iirfilt_sos_block_parity,"IIR SOS execute_block parity across types, orders, lengths and scale","filter,iirfilt",0.1)
{
    const unsigned int orders[]  = {2, 4, 6, 8, 10, 16};
    const unsigned int lengths[] = {0, 1, 2, 3, 4, 5, 7, 16, 511, 512, 513, 1025};
    const unsigned int n_orders  = sizeof(orders)  / sizeof(orders[0]);
    const unsigned int n_lengths = sizeof(lengths) / sizeof(lengths[0]);
    const unsigned int max_n     = 1025;
    const unsigned int tail_n    = 8;
    const float        tol       = 1e-5f;

    float         xr[max_n + tail_n], yr_ref[max_n + tail_n], yr_blk[max_n + tail_n];
    float complex xc[max_n + tail_n], yc_ref[max_n + tail_n], yc_blk[max_n + tail_n];

    unsigned int i;
    for (i = 0; i < max_n + tail_n; i++) {
        xr[i] = sinf(0.17f * i) + 0.35f * cosf(0.41f * i);
        xc[i] = sinf(0.13f * i) + _Complex_I * cosf(0.29f * i);
    }

    unsigned int oi, li;
    for (oi = 0; oi < n_orders; oi++) {
        unsigned int order = orders[oi];
        for (li = 0; li < n_lengths; li++) {
            unsigned int n = lengths[li];

            // rrrf
            iirfilt_rrrf qr_ref = iirfilt_rrrf_create_lowpass(order, 0.2f);
            iirfilt_rrrf qr_blk = iirfilt_rrrf_create_lowpass(order, 0.2f);
            iirfilt_rrrf_set_scale(qr_ref, 1.35f);
            iirfilt_rrrf_set_scale(qr_blk, 1.35f);
            for (i = 0; i < n; i++)
                iirfilt_rrrf_execute(qr_ref, xr[i], &yr_ref[i]);
            iirfilt_rrrf_execute_block(qr_blk, xr, n, yr_blk);
            for (i = 0; i < n; i++)
                LIQUID_CHECK_DELTA(yr_blk[i], yr_ref[i], tol);
            // continuation samples verify final DF2 state writeback
            for (i = 0; i < tail_n; i++) {
                float a, b;
                iirfilt_rrrf_execute(qr_ref, xr[n + i], &a);
                iirfilt_rrrf_execute(qr_blk, xr[n + i], &b);
                LIQUID_CHECK_DELTA(b, a, tol);
            }
            iirfilt_rrrf_destroy(qr_ref);
            iirfilt_rrrf_destroy(qr_blk);

            // crcf
            iirfilt_crcf qc_ref = iirfilt_crcf_create_lowpass(order, 0.2f);
            iirfilt_crcf qc_blk = iirfilt_crcf_create_lowpass(order, 0.2f);
            iirfilt_crcf_set_scale(qc_ref, 0.75f);
            iirfilt_crcf_set_scale(qc_blk, 0.75f);
            for (i = 0; i < n; i++)
                iirfilt_crcf_execute(qc_ref, xc[i], &yc_ref[i]);
            iirfilt_crcf_execute_block(qc_blk, xc, n, yc_blk);
            for (i = 0; i < n; i++) {
                LIQUID_CHECK_DELTA(crealf(yc_blk[i]), crealf(yc_ref[i]), tol);
                LIQUID_CHECK_DELTA(cimagf(yc_blk[i]), cimagf(yc_ref[i]), tol);
            }
            for (i = 0; i < tail_n; i++) {
                float complex a, b;
                iirfilt_crcf_execute(qc_ref, xc[n + i], &a);
                iirfilt_crcf_execute(qc_blk, xc[n + i], &b);
                LIQUID_CHECK_DELTA(crealf(b), crealf(a), tol);
                LIQUID_CHECK_DELTA(cimagf(b), cimagf(a), tol);
            }
            iirfilt_crcf_destroy(qc_ref);
            iirfilt_crcf_destroy(qc_blk);

            // cccf (complex coefficients + complex scale)
            iirfilt_cccf qcc_ref = iirfilt_cccf_create_lowpass(order, 0.2f);
            iirfilt_cccf qcc_blk = iirfilt_cccf_create_lowpass(order, 0.2f);
            iirfilt_cccf_set_scale(qcc_ref, 0.8f - 0.3f * _Complex_I);
            iirfilt_cccf_set_scale(qcc_blk, 0.8f - 0.3f * _Complex_I);
            for (i = 0; i < n; i++)
                iirfilt_cccf_execute(qcc_ref, xc[i], &yc_ref[i]);
            iirfilt_cccf_execute_block(qcc_blk, xc, n, yc_blk);
            for (i = 0; i < n; i++) {
                LIQUID_CHECK_DELTA(crealf(yc_blk[i]), crealf(yc_ref[i]), tol);
                LIQUID_CHECK_DELTA(cimagf(yc_blk[i]), cimagf(yc_ref[i]), tol);
            }
            for (i = 0; i < tail_n; i++) {
                float complex a, b;
                iirfilt_cccf_execute(qcc_ref, xc[n + i], &a);
                iirfilt_cccf_execute(qcc_blk, xc[n + i], &b);
                LIQUID_CHECK_DELTA(crealf(b), crealf(a), tol);
                LIQUID_CHECK_DELTA(cimagf(b), cimagf(a), tol);
            }
            iirfilt_cccf_destroy(qcc_ref);
            iirfilt_cccf_destroy(qcc_blk);
        }
    }
}

LIQUID_AUTOTEST(iirfilt_sos_block_aliasing,"IIR SOS execute_block in-place, backward and forward overlap","filter,iirfilt",0.1)
{
    const unsigned int orders[]  = {4, 8, 10};
    const unsigned int lengths[] = {1, 2, 3, 4, 5, 17, 515};
    const unsigned int n_orders  = sizeof(orders)  / sizeof(orders[0]);
    const unsigned int n_lengths = sizeof(lengths) / sizeof(lengths[0]);
    const unsigned int max_n     = 515;
    const unsigned int shift     = 3;
    const float        tol       = 1e-5f;

    float complex buf_ref[max_n + shift];
    float complex buf_blk[max_n + shift];
    float         rbuf_ref[max_n + shift];
    float         rbuf_blk[max_n + shift];

    unsigned int oi, li, i;
    for (oi = 0; oi < n_orders; oi++) {
        for (li = 0; li < n_lengths; li++) {
            unsigned int n = lengths[li];
            unsigned int mode;
            for (mode = 0; mode < 3; mode++) {
                // mode 0: in-place (y == x)
                // mode 1: backward overlap (y < x)
                // mode 2: forward overlap (x < y < x + n)
                unsigned int x_off = (mode == 1) ? 1 : 0;
                unsigned int y_off = (mode == 2) ? 1 : 0;

                for (i = 0; i < n + shift; i++) {
                    buf_ref[i] = buf_blk[i] = sinf(0.11f * i) + _Complex_I * cosf(0.19f * i);
                    rbuf_ref[i] = rbuf_blk[i] = sinf(0.11f * i) + 0.25f * cosf(0.23f * i);
                }

                // crcf
                iirfilt_crcf q_ref = iirfilt_crcf_create_lowpass(orders[oi], 0.2f);
                iirfilt_crcf q_blk = iirfilt_crcf_create_lowpass(orders[oi], 0.2f);
                iirfilt_crcf_set_scale(q_ref, 1.1f);
                iirfilt_crcf_set_scale(q_blk, 1.1f);
                for (i = 0; i < n; i++)
                    iirfilt_crcf_execute(q_ref, buf_ref[x_off + i], &buf_ref[y_off + i]);
                iirfilt_crcf_execute_block(q_blk, buf_blk + x_off, n, buf_blk + y_off);
                for (i = 0; i < n; i++) {
                    LIQUID_CHECK_DELTA(crealf(buf_blk[y_off + i]), crealf(buf_ref[y_off + i]), tol);
                    LIQUID_CHECK_DELTA(cimagf(buf_blk[y_off + i]), cimagf(buf_ref[y_off + i]), tol);
                }
                iirfilt_crcf_destroy(q_ref);
                iirfilt_crcf_destroy(q_blk);

                // rrrf
                iirfilt_rrrf qr_ref = iirfilt_rrrf_create_lowpass(orders[oi], 0.2f);
                iirfilt_rrrf qr_blk = iirfilt_rrrf_create_lowpass(orders[oi], 0.2f);
                for (i = 0; i < n; i++)
                    iirfilt_rrrf_execute(qr_ref, rbuf_ref[x_off + i], &rbuf_ref[y_off + i]);
                iirfilt_rrrf_execute_block(qr_blk, rbuf_blk + x_off, n, rbuf_blk + y_off);
                for (i = 0; i < n; i++)
                    LIQUID_CHECK_DELTA(rbuf_blk[y_off + i], rbuf_ref[y_off + i], tol);
                iirfilt_rrrf_destroy(qr_ref);
                iirfilt_rrrf_destroy(qr_blk);
            }
        }
    }
}

LIQUID_AUTOTEST(iirfilt_sos_a0_norm,"IIR SOS create_sos normalization with non-unit a0","filter,iirfilt",0.1)
{
    const float tol = 1e-5f;
    // Two second-order sections with non-unit a0 (2.5 and -1.5)
    float B_scaled[6] = { 0.50f,  1.00f,  0.50f, -0.30f, -0.60f, -0.30f };
    float A_scaled[6] = { 2.50f, -1.25f,  0.50f, -1.50f,  0.60f, -0.15f };
    float B_norm[6]   = { 0.20f,  0.40f,  0.20f,  0.20f,  0.40f,  0.20f };
    float A_norm[6]   = { 1.00f, -0.50f,  0.20f,  1.00f, -0.40f,  0.10f };

    iirfilt_crcf q_scaled = iirfilt_crcf_create_sos(B_scaled, A_scaled, 2);
    iirfilt_crcf q_norm   = iirfilt_crcf_create_sos(B_norm,   A_norm,   2);

    const unsigned int n = 64;
    float complex x[n], y_scaled[n], y_norm[n];
    unsigned int i;
    for (i = 0; i < n; i++)
        x[i] = sinf(0.21f * i) + _Complex_I * cosf(0.13f * i);

    iirfilt_crcf_execute_block(q_scaled, x, n, y_scaled);
    iirfilt_crcf_execute_block(q_norm,   x, n, y_norm);
    for (i = 0; i < n; i++) {
        LIQUID_CHECK_DELTA(crealf(y_scaled[i]), crealf(y_norm[i]), tol);
        LIQUID_CHECK_DELTA(cimagf(y_scaled[i]), cimagf(y_norm[i]), tol);
    }

    LIQUID_CHECK_DELTA(iirfilt_crcf_groupdelay(q_scaled, 0.1f),
                       iirfilt_crcf_groupdelay(q_norm,   0.1f), tol);

    iirfilt_crcf_destroy(q_scaled);
    iirfilt_crcf_destroy(q_norm);
}

