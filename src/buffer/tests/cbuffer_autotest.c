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
// circular buffer autotest
//

#include <stdlib.h>
#include "liquid.autotest.h"
#include "liquid.internal.h"

LIQUID_AUTOTEST(cbufferf,"floating-point cbuffer","buffer,cbuffer",0.1)
{
    // input array of values
    float v[] = {1, 2, 3, 4, 5, 6, 7, 8};

    // output test arrays
    float test1[] = {1, 2, 3, 4};
    float test2[] = {3, 4, 1, 2, 3, 4, 5, 6, 7, 8};
    float test3[] = {3, 4, 5, 6, 7, 8};
    float test4[] = {3, 4, 5, 6, 7, 8, 1, 2, 3};
    float *r;                   // output read pointer
    unsigned int num_requested; // number of samples requested
    unsigned int num_read;      // number of samples read

    // create new circular buffer with 10 elements
    cbufferf q = cbufferf_create(10);
    // cbuffer: { <empty> }
    LIQUID_CHECK( cbufferf_is_empty(q) );

    // part 1: write 4 elements to the buffer
    cbufferf_write(q, v, 4);
    // cbuffer: {1 2 3 4}
    LIQUID_CHECK(! cbufferf_is_empty(q) );

    // part 2: try to read 4 elements
    num_requested = 4;
    cbufferf_read(q, num_requested, &r, &num_read);
    LIQUID_CHECK(num_read == 4);
    LIQUID_CHECK_ARRAY(r,test1,4*sizeof(float));

    // part 3: release two elements, write 8 more, read 10
    cbufferf_release(q, 2);
    // cbuffer: {3 4}
    cbufferf_write(q, v, 8);
    // cbuffer: {3 4 1 2 3 4 5 6 7 8}
    num_requested = 10;
    cbufferf_read(q, num_requested, &r, &num_read);
    LIQUID_CHECK(num_read == 10);
    LIQUID_CHECK_ARRAY(r,test2,10*sizeof(float));

    // part 4: pop single element from buffer
    LIQUID_CHECK( cbufferf_size(q) ==  10    );
    cbufferf_pop(q, r);
    // cbuffer: {4 1 2 3 4 5 6 7 8}
    LIQUID_CHECK( cbufferf_size(q) ==   9    );
    LIQUID_CHECK( *r ==                 3.0f );

    // part 5: release three elements, and try reading 10
    cbufferf_release(q, 3);
    // cbuffer: {3 4 5 6 7 8}
    num_requested = 10;
    cbufferf_read(q, num_requested, &r, &num_read);
    LIQUID_CHECK(num_read == 6);
    LIQUID_CHECK_ARRAY(r,test3,6*sizeof(float));

    // part 6: test pushing multiple elements
    cbufferf_push(q, 1);
    cbufferf_push(q, 2);
    cbufferf_push(q, 3);
    // cbuffer: {3 4 5 6 7 8 1 2 3}
    num_requested = 10;
    cbufferf_read(q, num_requested, &r, &num_read);
    LIQUID_CHECK(num_read == 9);
    LIQUID_CHECK_ARRAY(r,test4,9*sizeof(float));

    // part 7: add one more element; buffer should be full
    LIQUID_CHECK(! cbufferf_is_full(q) );
    cbufferf_push(q, 1);
    // cbuffer: {3 4 5 6 7 8 1 2 3 1}
    LIQUID_CHECK( cbufferf_is_full(q) );

    // memory leaks are evil
    cbufferf_destroy(q);
}


LIQUID_AUTOTEST(cbuffercf,"complex float complexing point cbuffer","buffer,cbuffer",0.1)
{
    // input array of values
    float complex v[] = {1.0 - 1.0 * _Complex_I,
                         2.0 + 2.0 * _Complex_I,
                         3.0 - 3.0 * _Complex_I,
                         4.0 + 4.0 * _Complex_I,
                         5.0 - 5.0 * _Complex_I,
                         6.0 + 6.0 * _Complex_I,
                         7.0 - 7.0 * _Complex_I,
                         8.0 + 8.0 * _Complex_I};

    // output test arrays
    float complex test1[] = {1.0 - 1.0 * _Complex_I,
                             2.0 + 2.0 * _Complex_I,
                             3.0 - 3.0 * _Complex_I,
                             4.0 + 4.0 * _Complex_I};
    float complex test2[] = {3.0 - 3.0 * _Complex_I,
                             4.0 + 4.0 * _Complex_I,
                             1.0 - 1.0 * _Complex_I,
                             2.0 + 2.0 * _Complex_I,
                             3.0 - 3.0 * _Complex_I,
                             4.0 + 4.0 * _Complex_I,
                             5.0 - 5.0 * _Complex_I,
                             6.0 + 6.0 * _Complex_I,
                             7.0 - 7.0 * _Complex_I,
                             8.0 + 8.0 * _Complex_I};
    float complex test3[] = {3.0 - 3.0 * _Complex_I,
                             4.0 + 4.0 * _Complex_I,
                             5.0 - 5.0 * _Complex_I,
                             6.0 + 6.0 * _Complex_I,
                             7.0 - 7.0 * _Complex_I,
                             8.0 + 8.0 * _Complex_I};
    float complex test4[] = {3.0 - 3.0 * _Complex_I,
                             4.0 + 4.0 * _Complex_I,
                             5.0 - 5.0 * _Complex_I,
                             6.0 + 6.0 * _Complex_I,
                             7.0 - 7.0 * _Complex_I,
                             8.0 + 8.0 * _Complex_I,
                             1.0 - 1.0 * _Complex_I,
                             2.0 + 2.0 * _Complex_I,
                             3.0 - 3.0 * _Complex_I};
    float complex *r;           // output read pointer
    unsigned int num_requested; // number of samples requested
    unsigned int num_read;      // number of samples read

    // create new circular buffer with 10 elements
    cbuffercf q = cbuffercf_create(10);
    // cbuffer: { <empty> }
    LIQUID_CHECK( cbuffercf_is_empty(q) );

    // part 1: write 4 elements to the buffer
    cbuffercf_write(q, v, 4);
    // cbuffer: {1 2 3 4}
    LIQUID_CHECK(! cbuffercf_is_empty(q) );

    // part 2: try to read 4 elements
    num_requested = 4;
    cbuffercf_read(q, num_requested, &r, &num_read);
    LIQUID_CHECK(num_read == 4);
    LIQUID_CHECK_ARRAY(r,test1,4*sizeof(float complex));

    // part 3: release two elements, write 8 more, read 10
    cbuffercf_release(q, 2);
    // cbuffer: {3 4}
    cbuffercf_write(q, v, 8);
    // cbuffer: {3 4 1 2 3 4 5 6 7 8}
    num_requested = 10;
    cbuffercf_read(q, num_requested, &r, &num_read);
    LIQUID_CHECK(num_read == 10);
    LIQUID_CHECK_ARRAY(r,test2,10*sizeof(float complex));

    // part 4: pop single element from buffer
    LIQUID_CHECK( cbuffercf_size(q) ==  10    );
    cbuffercf_pop(q, r);
    // cbuffer: {4 1 2 3 4 5 6 7 8}
    LIQUID_CHECK( cbuffercf_size(q) ==   9    );
    LIQUID_CHECK( crealf(*r) ==          3.0f );
    LIQUID_CHECK( cimagf(*r) ==         -3.0f );

    // part 5: release three elements, and try reading 10
    cbuffercf_release(q, 3);
    // cbuffer: {3 4 5 6 7 8}
    num_requested = 10;
    cbuffercf_read(q, num_requested, &r, &num_read);
    LIQUID_CHECK(num_read == 6);
    LIQUID_CHECK_ARRAY(r,test3,6*sizeof(float complex));

    // part 6: test pushing multiple elements
    cbuffercf_push(q, 1.0 - 1.0 * _Complex_I);
    cbuffercf_push(q, 2.0 + 2.0 * _Complex_I);
    cbuffercf_push(q, 3.0 - 3.0 * _Complex_I);
    // cbuffer: {3 4 5 6 7 8 1 2 3}
    num_requested = 10;
    cbuffercf_read(q, num_requested, &r, &num_read);
    LIQUID_CHECK(num_read == 9);
    LIQUID_CHECK_ARRAY(r,test4,9*sizeof(float complex));

    // part 7: add one more element; buffer should be full
    LIQUID_CHECK(! cbuffercf_is_full(q) );
    cbuffercf_push(q, 1.0 - 1.0 * _Complex_I);
    // cbuffer: {3 4 5 6 7 8 1 2 3 1}
    LIQUID_CHECK( cbuffercf_is_full(q) );

    // memory leaks are evil
    cbuffercf_destroy(q);
}

LIQUID_AUTOTEST(cbufferf_flow,"test general cbuffer flow","buffer,cbuffer",0.1)
{
    // options
    unsigned int max_size     =   48; // maximum number of elements in buffer
    unsigned int max_read     =   17; // maximum number of elements to read
    unsigned int num_elements = 1200; // total number of elements for run

    // flag to indicate if test was successful
    int success = 1;

    // temporary buffer to write samples before sending to cbuffer
    float write_buffer[max_size];

    // create new circular buffer
    cbufferf q = cbufferf_create_max(max_size, max_read);

    //
    unsigned i;
    unsigned write_id = 0;  // running total number of values written
    unsigned read_id  = 0;  // running total number of values read

    // continue running until
    while (1) {
        // write some values
        unsigned int num_available_to_write = cbufferf_space_available(q);

        // write samples if space is available
        if (num_available_to_write > 0) {
            // number of elements to write
            unsigned int num_to_write = (rand() % num_available_to_write) + 1;

            // generate samples to write
            for (i=0; i<num_to_write; i++) {
                write_buffer[i] = (float)(write_id);
                write_id++;
            }

            // write samples
            cbufferf_write(q, write_buffer, num_to_write);
        }

        // read some values
        unsigned int num_available_to_read = cbufferf_size(q);
        
        // read samples if available
        if (num_available_to_read > 0) {
            // number of elements to read
            unsigned int num_to_read = rand() % num_available_to_read;

            // read samples
            float *r;               // output read pointer
            unsigned int num_read;  // number of samples read
            cbufferf_read(q, num_to_read, &r, &num_read);

            // compare results
            for (i=0; i<num_read; i++) {
                liquid_log_debug(" %s read %12.0f, expected %12u", r[i] == (float)read_id ? " " : "*", r[i], read_id);

                if (r[i] != (float)read_id)
                    success = 0;
                read_id++;
            }

            // release all the samples that were read
            cbufferf_release(q, num_read);
        }

        // stop on fail or upon completion
        if (!success || read_id >= num_elements)
            break;
    }
    
    // ensure test was successful
    LIQUID_CHECK(success == 1);

    // destroy object
    cbufferf_destroy(q);
}

LIQUID_AUTOTEST(cbufferf_read_partial_wrap,
    "read only requested elements across wrap",
    "buffer,cbuffer",
    0.1)
{
    float input[10];
    float append[4] = {10, 11, 12, 13};
    float expected[4] = {7, 8, 9, 10};
    float *r;
    unsigned int num_read;
    unsigned int i;

    for (i=0; i<10; i++)
        input[i] = i;

    cbufferf q = cbufferf_create_max(10, 8);
    cbufferf_write(q, input, 10);
    cbufferf_release(q, 7);
    cbufferf_write(q, append, 4);
    cbufferf_read(q, 4, &r, &num_read);

    LIQUID_CHECK(num_read == 4);
    LIQUID_CHECK_ARRAY(r, expected, sizeof(expected));
    cbufferf_destroy(q);
}

LIQUID_AUTOTEST(cbufferf_index_wrap,
    "wrap single-sample circular-buffer indices",
    "buffer,cbuffer",
    0.1)
{
    float input[5] = {0, 1, 2, 3, 4};
    float value;
    unsigned int i;

    cbufferf q = cbufferf_create(5);
    cbufferf_write(q, input, 5);
    cbufferf_release(q, 4);
    cbufferf_release(q, 1);
    LIQUID_CHECK(cbufferf_is_empty(q));

    for (i=0; i<20; i++) {
        LIQUID_CHECK(cbufferf_push(q, (float)i) == LIQUID_OK);
        LIQUID_CHECK(cbufferf_pop(q, &value) == LIQUID_OK);
        LIQUID_CHECK(value == (float)i);
    }
    cbufferf_destroy(q);
}

LIQUID_AUTOTEST(cbufferf_config,"test cbuffer configurations","buffer,cbuffer",0.1)
{
    _liquid_error_downgrade_enable();
    // options
    unsigned int max_size = 48; // maximum number of elements in buffer
    unsigned int max_read = 17; // maximum number of elements to read
    float        value;

    // create new circular buffer
    cbufferf q = cbufferf_create_max(max_size, max_read);

    // ensure test was successful
    LIQUID_CHECK(cbufferf_max_size(q) ==  max_size);
    LIQUID_CHECK(cbufferf_max_read(q) ==  max_read);

    // fill buffer with zeros
    while (cbufferf_space_available(q))
        LIQUID_CHECK(cbufferf_push(q,0) ==  LIQUID_OK);

    // ensure no errors with printing
    LIQUID_CHECK(cbufferf_print(q) ==  LIQUID_OK);

    // buffer full; cannot write more
    LIQUID_CHECK(cbufferf_push(q,0) !=  LIQUID_OK);

    // reset
    cbufferf_reset(q);

    // buffer empty; cannot pop element or release any values
    LIQUID_CHECK(cbufferf_pop    (q,&value) !=  LIQUID_OK);
    LIQUID_CHECK(cbufferf_release(q,1) !=       LIQUID_OK);

    // destroy object
    cbufferf_destroy(q);
    _liquid_error_downgrade_disable();
}

LIQUID_AUTOTEST(cbuffer_copy,"test cbuffer copy","buffer,cbuffer",0.1)
{
    // create base object
    unsigned int wlen = 20;
    cbuffercf q0 = cbuffercf_create(wlen);

    // write some values
    unsigned int i;
    for (i=0; i<wlen; i++) {
        float complex v = randnf() + _Complex_I*randnf();
        cbuffercf_push(q0, v);
    }
    cbuffercf_release(q0, 13);

    // copy object
    cbuffercf q1 = cbuffercf_copy(q0);

    // write a few more values
    for (i=0; i<12; i++) {
        float complex v = randnf() + _Complex_I*randnf();
        cbuffercf_push(q0, v);
        cbuffercf_push(q1, v);
    }
    cbuffercf_release(q0, 4);
    cbuffercf_release(q1, 4);

    // check object values
    LIQUID_CHECK(cbuffercf_space_available(q0) == cbuffercf_space_available(q1));

    // read buffers and compare
    unsigned int n = cbuffercf_space_available(q0), nr0, nr1;
    float complex * r0, * r1;
    cbuffercf_read(q0, n, &r0, &nr0);
    cbuffercf_read(q1, n, &r1, &nr1);
    // check that number of elements read is the same
    LIQUID_CHECK(nr0 ==  nr1);
    // check that values are the same
    LIQUID_CHECK_ARRAY(r0, r1, nr0*sizeof(float complex));

    // destroy objects
    cbuffercf_destroy(q0);
    cbuffercf_destroy(q1);
}

