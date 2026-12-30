// SPDX-License-Identifier: MIT
#include "dsp.h"

#include <math.h>
#include <stdlib.h>

struct fft {
	size_t length;
	float complex *twiddle; /* exp(-2 pi i k / length), k < length / 2 */
};

struct fft *fft_new(size_t length)
{
	struct fft *fft;

	if (length < 2 || (length & (length - 1)) != 0)
		return NULL;
	fft = malloc(sizeof(*fft));
	if (!fft)
		return NULL;
	fft->length = length;
	fft->twiddle = malloc(length / 2 * sizeof(*fft->twiddle));
	if (!fft->twiddle) {
		free(fft);
		return NULL;
	}
	for (size_t k = 0; k < length / 2; k++) {
		double angle = -2.0 * M_PI * (double)k / (double)length;

		fft->twiddle[k] = (float)cos(angle) + (float)sin(angle) * I;
	}
	return fft;
}

void fft_free(struct fft *fft)
{
	if (fft)
		free(fft->twiddle);
	free(fft);
}

void fft_forward(const struct fft *fft, float complex *data)
{
	size_t n = fft->length;

	for (size_t i = 1, j = 0; i < n; i++) { /* bit-reversed order */
		size_t bit = n >> 1;

		for (; j & bit; bit >>= 1)
			j ^= bit;
		j ^= bit;
		if (i < j) {
			float complex swap = data[i];

			data[i] = data[j];
			data[j] = swap;
		}
	}
	for (size_t half = 1; half < n; half *= 2) {
		size_t stride = n / (2 * half);

		for (size_t start = 0; start < n; start += 2 * half) {
			for (size_t k = 0; k < half; k++) {
				float complex w = fft->twiddle[k * stride];
				float complex b = data[start + k + half];
				float re = crealf(w) * crealf(b) - cimagf(w) * cimagf(b);
				float im = crealf(w) * cimagf(b) + cimagf(w) * crealf(b);
				float complex a = data[start + k];

				b = re + im * I;
				data[start + k] = a + b;
				data[start + k + half] = a - b;
			}
		}
	}
}

void fft_inverse(const struct fft *fft, float complex *data)
{
	float scale = 1.0f / (float)fft->length;

	for (size_t i = 0; i < fft->length; i++)
		data[i] = conjf(data[i]);
	fft_forward(fft, data);
	for (size_t i = 0; i < fft->length; i++)
		data[i] = conjf(data[i]) * scale;
}
