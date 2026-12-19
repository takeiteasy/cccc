static int mtx_trylock(mtx_t *mtx) {
    pthread_mutex_t *host = __cccc_ensure_mtx(mtx);
    if (!host) return __CCCC_THRD_ERROR;
    int rc = pthread_mutex_trylock(host);
    if (rc == 0) return 0;
    return rc == EBUSY ? __CCCC_THRD_BUSY : __CCCC_THRD_ERROR;
}
