static int mtx_init(mtx_t *mtx, int type) {
    if (!mtx || type < 0 || type > 3) return __CCCC_THRD_ERROR;
    mtx->__handle = NULL;
    mtx->__type = type;
    return __cccc_ensure_mtx(mtx) ? 0 : __CCCC_THRD_ERROR;
}
