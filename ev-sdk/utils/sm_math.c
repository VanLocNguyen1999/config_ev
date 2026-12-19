
#include "sm_math.h"
#include "stdio.h"
#include "math.h"

int8_t sm_math_check_float_equal(float a, float b, float epsilon) {
    return fabs(a - b) < epsilon;
}

uint32_t sm_math_get_two_complement_value(uint32_t _number){
    return ~_number + 1;
}

int32_t sm_math_compare_char_arr(char* _first, char* _second, uint32_t _len){
    if(!_first || !_second){
        return -2;
    }
    for(uint32_t i = 0; i < _len; i++){
        if(_first[i] < _second[i]){
            return -1;
        }
        if(_first[i] > _second[i]){
            return 1;
        }
    }
    return 0;
}

void minmax16(const uint16_t *a, uint16_t *pmin, uint16_t *pmax, uint8_t num) {

	uint16_t mn, mx;
	if (a[0] < a[1]) {
		mn = a[0];
		mx = a[1];
	} else {
		mn = a[1];
		mx = a[0];
	}

	for (int i = 2; i < num; i += 2) {
		uint16_t x = a[i], y = a[i + 1];
		if (x > y) {
			uint16_t t = x;
			x = y;
			y = t;
		}
		if (x < mn)
			mn = x;
		if (y > mx)
			mx = y;
	}
	*pmin = mn;
	*pmax = mx;
}

void minmax8(const uint8_t *a, uint8_t *pmin, uint8_t *pmax, uint8_t num) {

	uint8_t mn, mx;
	if (a[0] < a[1]) {
		mn = a[0];
		mx = a[1];
	} else {
		mn = a[1];
		mx = a[0];
	}

	for (int i = 2; i < num; i += 2) {
		uint8_t x = a[i], y = a[i + 1];
		if (x > y) {
			uint8_t t = x;
			x = y;
			y = t;
		}
		if (x < mn)
			mn = x;
		if (y > mx)
			mx = y;
	}
	*pmin = mn;
	*pmax = mx;
}


void diff_min_max(const uint16_t *a, const uint16_t *b, int32_t *min,
		int32_t *max, uint8_t num) {
	int32_t d = (int32_t) a[0] - (int32_t) b[0];
	*min = *max = d;

	for (uint8_t i = 1; i < num; i++) {
		d = (int32_t) a[i] - (int32_t) b[i];
		if (d > *max)
			*max = d;
		if (d < *min)
			*min = d;
	}
}
