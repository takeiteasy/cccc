static int mtx_unlock(mtx_t *mtx) {
    if (!mtx || !mtx->__handle) return __CCCC_THRD_ERROR;
    return pthread_mutex_unlock((pthread_mutex_t *)mtx->__handle) == 0 ? 0 : __CCCC_THRD_ERROR;
}
