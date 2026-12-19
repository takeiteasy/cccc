#if 0
// never
#endif
#ifdef UNDEFINED
// never
#elif 0
// never
#else
int skipped_live; // live
#endif
