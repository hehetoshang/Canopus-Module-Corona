#include "canopus_module_entry.h"
#include "band10_port.h"
#include "corona_runtime.h"
#include "manager_state.h"
#include "manager_ui.h"

static const struct canopus_context_v1 *active_ctx;
static struct rh_transfer_ui_state transfer_state;
static int (*cancel_transfer)(void);
static int receive_active;

void rh_manager_get_transfer_state(struct rh_transfer_ui_state *out)
{
    *out = transfer_state;
}

int rh_manager_set_transfer_state(const struct rh_transfer_ui_state *state)
{
    transfer_state = *state;
    return 0;
}

void rh_module_set_transfer_cancel(int (*cancel)(void))
{
    cancel_transfer = cancel;
}

int rh_module_cancel_transfer(void)
{
    return cancel_transfer ? cancel_transfer() : CANOPUS_SVC_ERR_UNSUPPORTED;
}

int band10_receive_start(const struct canopus_context_v1 *ctx)
{
    struct rh_manager_data *catalog;
    struct canopus_fs_stat directory;
    int rc;

    if (ctx != active_ctx || ctx == 0) return CANOPUS_SVC_ERR_STATE;
    if (receive_active) return 0;
    if (!canopus_services_has(ctx, CANOPUS_SVC_CONNECT, 1u) ||
        !canopus_services_has(ctx, CANOPUS_SVC_TIME, 1u))
        return CANOPUS_SVC_ERR_UNSUPPORTED;
    rc = rh_manager_ui_get_data(ctx, &catalog);
    if (rc != 0) return rc;
    /* The common receiver opens an absolute path. A relative mkdir lets the
     * Supervisor create the module's data root on a fresh installation. */
    rc = ctx->fs->mkdir(ctx, "incoming");
    if (rc == CANOPUS_SVC_ERR_EXIST) {
        rc = ctx->fs->stat(ctx, "incoming", &directory);
        if (rc == 0 && !directory.is_dir) return CANOPUS_SVC_ERR_NOTDIR;
    }
    if (rc != 0) return rc;
    rc = rh_connect_runtime_start(ctx);
    if (rc == 0) receive_active = 1;
    return rc;
}

void band10_receive_stop(void)
{
    if (receive_active) {
        receive_active = 0;
        rh_connect_runtime_stop();
    }
    transfer_state = (struct rh_transfer_ui_state){0};
}

int band10_receive_active(void)
{
    return receive_active;
}

static int32_t prepare(const struct canopus_context_v1 *ctx)
{
    (void)ctx;
    return 0;
}

static int32_t activate(const struct canopus_context_v1 *ctx)
{
    int rc = rh_manager_ui_register(ctx);
    if (rc == 0) active_ctx = ctx;
    return rc;
}

static int32_t deactivate(const struct canopus_context_v1 *ctx)
{
    if (ctx == active_ctx && ctx != 0) {
        band10_receive_stop();
        (void)ctx->ui->set_entry(ctx, 0);
        rh_manager_ui_reset_data();
        active_ctx = 0;
    }
    return 0;
}

static int32_t query(struct canopus_status_writer_v1 *writer)
{
    (void)writer;
    return 0;
}

static const struct canopus_module_descriptor_v1 descriptor = {
    .struct_size = sizeof(descriptor),
    .abi_major = CANOPUS_ABI_MAJOR,
    .abi_minor = CANOPUS_ABI_MINOR,
    .module_id = "corona",
    .module_version = CORONA_BAND10_VERSION,
    .build_id = "corona-band10-catalog-r3",
    .target_id = CANOPUS_TARGET_ID,
    .prepare = prepare,
    .activate = activate,
    .deactivate = deactivate,
    .stop = deactivate,
    .query = query,
};

CANOPUS_MODULE_ENTRY(descriptor)
