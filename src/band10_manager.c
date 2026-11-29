#include "band10_port.h"
#include "manager_state.h"
#include "manager_ui.h"
#include "canopus_memory.h"
#include "canopus_ui.h"

#define PAGE_SIZE 4u

enum view { HOME, CATALOG, DETAILS, RECEIVER, CANCEL_TRANSFER };
enum event {
    OPEN_CATALOG = 100, OPEN_RECEIVER, REFRESH, GO_BACK, PREVIOUS, NEXT,
    RECEIVE_START, RECEIVE_STOP, ASK_CANCEL, CONFIRM_CANCEL, SELECT_THEME,
};

static struct {
    const struct canopus_context_v1 *ctx;
    struct rh_manager_data *data;
    struct rh_manager_data_hooks hooks;
    enum view view;
    uint32_t page;
    uint32_t theme_count;
    char theme_ids[PAGE_SIZE][65];
    char selected[65];
    int catalog_error;
    int receive_error;
} manager;

static void copy_text(char *out, uint32_t size, const char *text)
{
    uint32_t len = 0;

    while (len + 1u < size && text[len] != '\0') {
        char c = text[len];
        out[len++] = c == '\n' || c == '\r' || c == '\t' ? ' ' : c;
    }
    /* If the next byte continues a UTF-8 character, omit its partial copy. */
    while (len && ((uint8_t)text[len] & 0xc0u) == 0x80u) --len;
    out[len] = '\0';
}

static int status(struct canopus_ui_tree_v1 *tree, uint32_t key,
                  const char *label, const char *value)
{
    const struct canopus_ui_status_row_props_v1 props = {
        sizeof(props), label, canopus_strlen(label), value, canopus_strlen(value)
    };
    return manager.ctx->ui->status_row(tree, key, &props);
}

static int text(struct canopus_ui_tree_v1 *tree, uint32_t key, const char *value)
{
    const struct canopus_ui_text_props_v1 props = {
        sizeof(props), value, canopus_strlen(value), CANOPUS_UI_TEXT_BODY
    };
    return manager.ctx->ui->text(tree, key, &props);
}

static int action(struct canopus_ui_tree_v1 *tree, uint32_t event,
                  const char *label, const char *detail)
{
    const struct canopus_ui_action_row_props_v1 props = {
        sizeof(props), label, canopus_strlen(label), detail, canopus_strlen(detail), event, 1u
    };
    return manager.ctx->ui->action_row(tree, event, &props);
}

int rh_manager_ui_get_data(const struct canopus_context_v1 *ctx,
                           struct rh_manager_data **out)
{
    int rc;

    if (!ctx || !out || (manager.ctx && manager.ctx != ctx))
        return CANOPUS_SVC_ERR_STATE;
    manager.ctx = ctx;
    if (!manager.data) {
        rc = rh_manager_data_create(ctx, &manager.hooks, &manager.data);
        if (rc) return rc;
    }
    *out = manager.data;
    return 0;
}

void rh_manager_ui_reset_data(void)
{
    if (manager.data) rh_manager_data_destroy(manager.data);
    manager.data = NULL;
    manager.ctx = NULL;
    manager.view = HOME;
    manager.page = 0;
    manager.catalog_error = 0;
    manager.receive_error = 0;
    manager.theme_count = 0;
}

int rh_manager_ui_set_data_hooks(const struct rh_manager_data_hooks *hooks)
{
    const struct rh_manager_data_hooks empty = {0};
    const struct rh_manager_data_hooks *next = hooks ? hooks : &empty;

    if (manager.data && (manager.hooks.remove_tree != next->remove_tree ||
                         manager.hooks.quickapp_icon != next->quickapp_icon ||
                         manager.hooks.cookie != next->cookie))
        return CANOPUS_SVC_ERR_STATE;
    manager.hooks = *next;
    return 0;
}

static void refresh_catalog(void)
{
    if (manager.data)
        manager.catalog_error = rh_manager_data_refresh(manager.data);
    else
        manager.catalog_error = rh_manager_ui_get_data(manager.ctx, &manager.data);
}

static int render_home(struct canopus_ui_tree_v1 *tree)
{
    int rc = text(tree, 3u, "可接收和查看资源包。系统样式应用不可用。");
    if (!rc) rc = action(tree, OPEN_CATALOG, "资源包列表", "查看已接收的资源");
    if (!rc) rc = action(tree, OPEN_RECEIVER, "资源传输",
                         band10_receive_active() ? "正在监听" : "监听已关闭");
    return rc;
}

static int render_catalog(struct canopus_ui_tree_v1 *tree)
{
    const uint32_t entries = rh_manager_data_order_count(manager.data);
    /* manager_data inserts one system-style entry even for an empty catalog. */
    const uint32_t count = entries ? entries - 1u : 0u;
    uint32_t ordinal = 0u;
    int rc = action(tree, GO_BACK, "返回首页", "");

    manager.theme_count = 0u;
    if (!rc) rc = action(tree, REFRESH, "刷新列表", "");
    if (rc) return rc;
    if (manager.catalog_error) {
        if (manager.catalog_error == CANOPUS_SVC_ERR_BUSY)
            return text(tree, 3u, "正在登记资源，请稍后刷新。");
        return text(tree, 3u, "资源索引读取失败，请刷新重试。");
    }
    if (!count) {
        manager.page = 0u;
        return text(tree, 3u, "暂无已接收的资源包。");
    }
    if (manager.page > (count - 1u) / PAGE_SIZE)
        manager.page = (count - 1u) / PAGE_SIZE;
    const uint32_t start = manager.page * PAGE_SIZE;
    for (uint32_t i = 0u; i < entries && manager.theme_count < PAGE_SIZE; ++i) {
        char id[65];
        char label[45];

        rc = rh_manager_data_order_get(manager.data, i, id, NULL);
        if (rc) return rc;
        if (canopus_strcmp(id, RH_MANAGER_SYSTEM) == 0 || ordinal++ < start) continue;
        copy_text(manager.theme_ids[manager.theme_count], sizeof(id), id);
        copy_text(label, sizeof(label), id);
        rc = action(tree, SELECT_THEME + manager.theme_count, label, "查看详情");
        if (rc) return rc;
        ++manager.theme_count;
    }
    if (manager.page) rc = action(tree, PREVIOUS, "上一页", "");
    if (!rc && start + manager.theme_count < count)
        rc = action(tree, NEXT, "下一页", "");
    return rc;
}

static int render_details(struct canopus_ui_tree_v1 *tree)
{
    const struct canopus_context_v1 *ctx = manager.ctx;
    struct rh_manager_metadata *meta;
    char label[64];
    char description[76];
    int rc = action(tree, GO_BACK, "返回列表", "");

    if (!rc) rc = status(tree, 3u, "资源标识", manager.selected);
    if (rc) return rc;
    if (!ctx->mem || !ctx->mem->alloc || !ctx->mem->free)
        return text(tree, 4u, "固件未提供详情读取服务。");
    meta = ctx->mem->alloc(ctx, sizeof(*meta));
    if (!meta) return text(tree, 4u, "内存不足，无法读取详情。");

    if (rh_manager_data_metadata(manager.data, manager.selected, meta)) {
        rc = text(tree, 4u, "资源详情读取失败。");
    } else {
        copy_text(label, sizeof(label), meta->name);
        if (label[0]) rc = status(tree, 4u, "名称", label);
        copy_text(label, sizeof(label), meta->author);
        if (!rc && meta->has_author && label[0])
            rc = status(tree, 5u, "作者", label);
        copy_text(label, sizeof(label), meta->version);
        if (!rc && meta->has_version && label[0])
            rc = status(tree, 6u, "版本", label);
        copy_text(description, sizeof(description), meta->description);
        if (!rc && description[0]) rc = text(tree, 7u, description);
    }
    ctx->mem->free(ctx, meta);
    return rc;
}

static const char *phase_label(uint8_t phase)
{
    switch (phase) {
    case RH_XFER_PHASE_RECEIVING: return "接收中";
    case RH_XFER_PHASE_VERIFYING: return "校验中";
    case RH_XFER_PHASE_INSTALLING: return "登记中";
    case RH_XFER_PHASE_INSTALLED: return "资源已登记";
    case RH_XFER_PHASE_ERROR: return "任务中断";
    case RH_XFER_PHASE_CANCELED: return "已取消";
    default: return "无活动任务";
    }
}

static int can_cancel(uint8_t phase)
{
    return phase == RH_XFER_PHASE_RECEIVING || phase == RH_XFER_PHASE_VERIFYING ||
           phase == RH_XFER_PHASE_INSTALLING || phase == RH_XFER_PHASE_ERROR;
}

static int render_receiver(struct canopus_ui_context_v1 *context,
                           struct canopus_ui_tree_v1 *tree)
{
    const struct canopus_ui_obj *ui = manager.ctx->ui;
    struct rh_transfer_ui_state transfer;
    const int active = band10_receive_active();
    int rc;

    rh_manager_get_transfer_state(&transfer);
    rc = action(tree, active ? RECEIVE_STOP : RECEIVE_START,
                active ? "关闭接收" : "开启接收", active ? "停止手机传输监听" : "随后在手机发送资源包");
    if (!rc) rc = status(tree, 3u, "监听状态", active ? "已开启" : "已关闭");
    if (!rc) rc = status(tree, 4u, "连接状态", active && transfer.remote_connected ? "已连接" : "未连接");
    if (!rc) rc = status(tree, 5u, "传输状态", phase_label(transfer.phase));
    if (!rc && transfer.archive_bytes && can_cancel(transfer.phase)) {
        char percent[5];
        uint32_t value = transfer.percent <= 100u ? transfer.percent : 100u;
        uint32_t pos = 0u;
        if (value == 100u) percent[pos++] = '1';
        if (value >= 10u) percent[pos++] = (char)('0' + (value / 10u) % 10u);
        percent[pos++] = (char)('0' + value % 10u);
        percent[pos++] = '%';
        percent[pos] = '\0';
        rc = status(tree, 6u, "接收进度", percent);
        if (!rc && ui->capabilities && ui->component &&
            (ui->capabilities(context) & CANOPUS_UI_CAP_PROGRESS)) {
            const struct canopus_ui_component_props_v1 bar = {
                .struct_size = sizeof(bar),
                .flags = CANOPUS_UI_NODE_FLAG_VISIBLE,
                .value = (int32_t)value,
                .maximum = 100,
            };
            rc = ui->component(tree, 8u, CANOPUS_UI_NODE_PROGRESS, &bar);
        }
    }
    if (!rc && manager.receive_error) rc = text(tree, 7u, "接收操作失败，请重试。");
    if (!rc) rc = action(tree, REFRESH, "刷新状态", "");
    if (!rc && active && can_cancel(transfer.phase))
        rc = action(tree, ASK_CANCEL, "取消传输", "需要确认");
    if (!rc) rc = action(tree, GO_BACK, "返回首页", "");
    return rc;
}

static int render_cancel(struct canopus_ui_tree_v1 *tree)
{
    int rc = text(tree, 3u, "确认取消本次传输？已登记的资源将保留。");
    if (!rc) rc = action(tree, GO_BACK, "返回传输页", "");
    if (!rc) rc = action(tree, CONFIRM_CANCEL, "确认取消", "");
    return rc;
}

static int render(struct canopus_ui_context_v1 *context)
{
    static const char *const titles[] = {
        "资源管理版", "资源包列表", "资源包详情", "资源传输", "取消传输"
    };
    const struct canopus_ui_obj *ui = manager.ctx->ui;
    const struct canopus_ui_navigation_page_props_v1 page = {
        sizeof(page), "Corona", sizeof("Corona") - 1u
    };
    const char *title = titles[manager.view];
    const struct canopus_ui_section_props_v1 section = {
        sizeof(section), title, canopus_strlen(title)
    };
    struct canopus_ui_tree_v1 *tree;
    int rc = ui->tree_begin(context, &tree);

    if (rc) return rc;
    rc = ui->navigation_page(tree, 1u, &page);
    if (!rc) rc = ui->section(tree, 2u, &section);
    if (!rc) {
        switch (manager.view) {
        case HOME: rc = render_home(tree); break;
        case CATALOG: rc = render_catalog(tree); break;
        case DETAILS: rc = render_details(tree); break;
        case RECEIVER: rc = render_receiver(context, tree); break;
        case CANCEL_TRANSFER: rc = render_cancel(tree); break;
        }
    }
    if (!rc) rc = ui->end(tree);
    if (!rc) rc = ui->end(tree);
    if (!rc) return ui->tree_commit(tree);
    ui->tree_abort(tree);
    return rc;
}

static int32_t on_open(const struct canopus_context_v1 *ctx,
                       struct canopus_ui_context_v1 *ui, void *cookie)
{
    (void)cookie;
    if (manager.ctx != ctx) return CANOPUS_SVC_ERR_STATE;
    manager.view = HOME;
    manager.page = 0u;
    return render(ui);
}

static int32_t on_event(const struct canopus_context_v1 *ctx,
                        struct canopus_ui_context_v1 *ui,
                        const struct canopus_ui_event_v1 *event, void *cookie)
{
    const uint32_t id = event->event_id;
    (void)cookie;

    if (manager.ctx != ctx || event->type != CANOPUS_UI_EVENT_ACTIVATE) return 0;
    switch (id) {
    case OPEN_CATALOG:
        manager.view = CATALOG;
        manager.page = 0u;
        refresh_catalog();
        break;
    case OPEN_RECEIVER: manager.view = RECEIVER; break;
    case REFRESH:
        if (manager.view == CATALOG) refresh_catalog();
        break;
    case GO_BACK:
        if (manager.view == DETAILS) manager.view = CATALOG;
        else if (manager.view == CANCEL_TRANSFER) manager.view = RECEIVER;
        else manager.view = HOME;
        break;
    case PREVIOUS:
        if (manager.page) --manager.page;
        break;
    case NEXT: ++manager.page; break;
    case RECEIVE_START: manager.receive_error = band10_receive_start(ctx); break;
    case RECEIVE_STOP:
        band10_receive_stop();
        manager.receive_error = 0;
        break;
    case ASK_CANCEL: manager.view = CANCEL_TRANSFER; break;
    case CONFIRM_CANCEL:
        manager.receive_error = rh_module_cancel_transfer();
        manager.view = RECEIVER;
        break;
    default:
        if (manager.view != CATALOG || id < SELECT_THEME ||
            id - SELECT_THEME >= manager.theme_count)
            return CANOPUS_UI_ERR_ARGUMENT;
        copy_text(manager.selected, sizeof(manager.selected), manager.theme_ids[id - SELECT_THEME]);
        manager.view = DETAILS;
        break;
    }
    return render(ui);
}

int rh_manager_ui_register(const struct canopus_context_v1 *ctx)
{
    static const struct canopus_ui_entry_v1 entry = {
        .struct_size = sizeof(entry),
        .label = "Corona",
        .on_open = on_open,
        .on_event = on_event,
    };
    const struct canopus_ui_obj *ui = ctx ? ctx->ui : NULL;

    if (!ui || !ui->set_entry || !ui->tree_begin || !ui->tree_commit ||
        !ui->tree_abort || !ui->end || !ui->navigation_page || !ui->section ||
        !ui->text || !ui->status_row || !ui->action_row) return CANOPUS_SVC_ERR_UNSUPPORTED;
    if (manager.ctx && manager.ctx != ctx) return CANOPUS_SVC_ERR_STATE;
    manager.ctx = ctx;
    return ui->set_entry(ctx, &entry);
}
