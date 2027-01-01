package main

/*
#cgo LDFLAGS: -framework CoreFoundation -framework AudioUnit -framework CoreAudio -framework AudioToolbox
#include <stdlib.h>
#include <stdint.h>
#include <mach/mach_time.h>
static double scale(void){
    mach_timebase_info_data_t t;
    if(mach_timebase_info(&t)!=KERN_SUCCESS || !t.denom)return 0;
    return (double)t.numer/t.denom;
}
void lan_risk(unsigned);
void lan_metrics(uint64_t*);
int lan_begin(unsigned,unsigned,int,const char*);
int lan_matches(const char*);
void lan_end(void);
void lan_volume(unsigned);
void lan_push(void*);
void lan_clear(void);
uint64_t lan_trimmed(void);
double lan_queue(void);
unsigned lan_calls(void);
int lan_test_render(void*,unsigned);
*/
import "C"
import "unsafe"

func machTicks() uint64  { return uint64(C.mach_absolute_time()) }
func machScale() float64 { return float64(C.scale()) }

type device struct{}

func (device) push(data []byte) {
	if len(data) == pcmBytes {
		C.lan_push(unsafe.Pointer(&data[0]))
	}
}
func (device) flush() { C.lan_clear() }
func (device) matches(uid string) bool {
	p := C.CString(uid)
	defer C.free(unsafe.Pointer(p))
	return C.lan_matches(p) != 0
}
func (device) start(id, volume int, mock bool, uid string) bool {
	p := C.CString(uid)
	defer C.free(unsafe.Pointer(p))
	test := 0
	if mock {
		test = 1
	}
	return C.lan_begin(C.uint(id), C.uint(volume), C.int(test), p) != 0
}
func (device) close()          { C.lan_end() }
func (device) volume(v int)    { C.lan_volume(C.uint(v)) }
func (device) calls() uint32   { return uint32(C.lan_calls()) }
func (device) trimmed() uint64 { return uint64(C.lan_trimmed()) }
func (device) queue() float64  { return float64(C.lan_queue()) }
func (device) render(dst []int16) bool {
	return len(dst) > 0 && C.lan_test_render(unsafe.Pointer(&dst[0]), C.uint(len(dst)/2)) == 0
}

func (device) risk(ms int) { C.lan_risk(C.uint(ms)) }
func (device) metrics() (m [4]uint64) {
	C.lan_metrics((*C.uint64_t)(unsafe.Pointer(&m[0])))
	return
}
