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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "liquid.autotest.h"
#include "liquid.internal.h"

LIQUID_AUTOTEST(reedsolomon_223_255,"Reed-Solomon codecs","fec,reedsolomon",0.1)
{
#if !LIBFEC_ENABLED
    LIQUID_WARN("convolutional, Reed-Solomon codes unavailable (install libfec)");
    return;
#endif

    unsigned int dec_msg_len = 223;

    // compute and test encoded message length
    unsigned int enc_msg_len = fec_get_enc_msg_length(LIQUID_FEC_RS_M8,dec_msg_len);
    LIQUID_CHECK( enc_msg_len ==  255 );

    // create arrays
    unsigned char msg_org[dec_msg_len]; // original message
    unsigned char msg_enc[enc_msg_len]; // encoded message
    unsigned char msg_rec[enc_msg_len]; // received message
    unsigned char msg_dec[dec_msg_len]; // decoded message

    // initialize original message
    unsigned int i;
    for (i=0; i<dec_msg_len; i++)
        msg_org[i] = i & 0xff;

    // create object
    fec q = fec_create(LIQUID_FEC_RS_M8,NULL);

    // encode message
    fec_encode(q, dec_msg_len, msg_org, msg_enc);
    
    // corrupt encoded message; can withstand up to 16 symbol errors
    memmove(msg_rec, msg_enc, enc_msg_len*sizeof(unsigned char));
    for (i=0; i<16; i++)
        msg_rec[i] ^= 0x75;

    // decode message
    fec_decode(q, dec_msg_len, msg_rec, msg_dec);

    // validate data are the same
    LIQUID_CHECK_ARRAY(msg_org, msg_dec, dec_msg_len);

    // clean up objects
    fec_destroy(q);
}

LIQUID_AUTOTEST(packetizer_rs_burst,
    "preserve RS symbols across an eight-byte burst",
    "fec,packetizer,reedsolomon",0.1)
{
#if !LIBFEC_ENABLED
    LIQUID_WARN("Reed-Solomon unavailable (install libfec)");
    return;
#endif
    // 219 payload bytes + CRC-32 fill one RS(255,223) codeword.
    unsigned char msg[219] = {0}, pkt[255], dec[219];
    packetizer p = packetizer_create(219, LIQUID_CRC_32, LIQUID_FEC_RS_M8, LIQUID_FEC_NONE);
    LIQUID_CHECK(packetizer_set_interleaver_depth(p, 0, 1) == LIQUID_OK);
    packetizer rx = packetizer_copy(p);
    packetizer_encode(p, msg, pkt);
    unsigned int i;
    for (i=0; i<8; i++)
        pkt[i] ^= 0xff;
    LIQUID_CHECK(packetizer_decode(rx, pkt, dec) == 1);
    LIQUID_CHECK_ARRAY(msg, dec, 219);
    packetizer_destroy(rx);
    packetizer_destroy(p);
}
