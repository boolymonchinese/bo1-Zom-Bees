// A stand-in for the engine library in the low-memory check: it has a lot of static data (the engine does too) and
// one symbol whose address shows where it was loaded.
extern "C" {
__attribute__((visibility("default"))) int bo1_probe_global = 41;
__attribute__((visibility("default"))) char bo1_probe_static[300u << 20];
}
