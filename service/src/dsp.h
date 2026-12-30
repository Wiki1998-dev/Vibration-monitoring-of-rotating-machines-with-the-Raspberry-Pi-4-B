/* SPDX-License-Identifier: MIT */
#ifndef DSP_H
#define DSP_H

#include <complex.h>
#include <stdbool.h>
#include <stddef.h>

/* Fourier transform of a fixed length, a power of two. */
struct fft;
struct fft *fft_new(size_t length);
void fft_free(struct fft *fft);
void fft_forward(const struct fft *fft, float complex *data);
void fft_inverse(const struct fft *fft, float complex *data); /* includes 1/n */

#endif
