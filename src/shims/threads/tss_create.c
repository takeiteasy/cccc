static int tss_create(tss_t *key, tss_dtor_t dtor) {
    pthread_key_t k;
    if (pthread_key_create(&k, dtor) != 0)
        return __CCCC_THRD_ERROR;
    *key = (tss_t)k;
    return 0;
}
