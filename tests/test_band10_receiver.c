#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "band10_port.h"
#include "canopus_ui.h"
#include "manager_state.h"
#include "manager_ui.h"

static struct canopus_context_v1 module;
static struct canopus_ui_context_v1 page;
static struct canopus_ui_entry_v1 entry;
static struct rh_transfer_ui_state transfer;
static int receiving;

int band10_receive_start(const struct canopus_context_v1 *ctx)
{
    assert(ctx == &module);
    receiving = 1;
    return 0;
}

void band10_receive_stop(void)
{
    receiving = 0;
    transfer = (struct rh_transfer_ui_state){0};
}

int band10_receive_active(void)
{
    return receiving;
}

void rh_manager_get_transfer_state(struct rh_transfer_ui_state *state)
{
    *state = transfer;
}

int rh_module_cancel_transfer(void)
{
    transfer.phase = RH_XFER_PHASE_CANCELED;
    return 0;
}

static int32_t set_entry(const struct canopus_context_v1 *ctx,
                         const struct canopus_ui_entry_v1 *registered)
{
    assert(ctx == &module);
    entry = *registered;
    return 0;
}

static int32_t apply(void *cookie, const struct canopus_ui_snapshot_v1 *snapshot)
{
    (void)cookie;
    (void)snapshot;
    return 0;
}

static int32_t dispatch(void *cookie, const struct canopus_ui_event_v1 *event)
{
    return entry.on_event(&module, cookie, event, entry.user_data);
}

static void activate(const char *label)
{
    const struct canopus_ui_snapshot_v1 *page_snapshot = canopus_ui_current(&page);

    assert(page_snapshot);
    for (uint16_t i = 0; i < page_snapshot->node_count; ++i) {
        const struct canopus_ui_node_v1 *node = &page_snapshot->nodes[i];
        if (node->type != CANOPUS_UI_NODE_ACTION_ROW ||
            strcmp(page_snapshot->strings + node->primary_off, label)) continue;

        const struct canopus_ui_event_v1 event = {
            .struct_size = sizeof(event),
            .generation = page_snapshot->generation,
            .key = node->key,
            .event_id = node->event_id,
            .type = CANOPUS_UI_EVENT_ACTIVATE,
        };
        assert(canopus_ui_dispatch_event(&page, &event) == 0);
        return;
    }
    assert(0 && "action is present");
}

static void expect_progress(const char *label, int bar_value)
{
    const struct canopus_ui_snapshot_v1 *page_snapshot = canopus_ui_current(&page);
    int statuses = 0;
    int bars = 0;

    assert(page_snapshot);
    for (uint16_t i = 0; i < page_snapshot->node_count; ++i) {
        const struct canopus_ui_node_v1 *node = &page_snapshot->nodes[i];
        if (node->type == CANOPUS_UI_NODE_STATUS_ROW &&
            !strcmp(page_snapshot->strings + node->primary_off, "接收进度")) {
            assert(label && !strcmp(page_snapshot->strings + node->secondary_off, label));
            ++statuses;
        }
        if (node->type == CANOPUS_UI_NODE_PROGRESS) {
            const struct canopus_ui_value_v1 *value = &page_snapshot->values[i];
            assert(value->minimum == 0 && value->maximum == 100);
            assert(value->value == bar_value);
            ++bars;
        }
    }
    assert(statuses == (label != NULL));
    assert(bars == (bar_value >= 0));
}

static void check_receiver(int with_bar)
{
    static const struct canopus_ui_obj ui = {
        .capabilities = canopus_ui_context_capabilities,
        .tree_begin = canopus_ui_tree_begin,
        .tree_commit = canopus_ui_tree_commit,
        .tree_abort = canopus_ui_tree_abort,
        .end = canopus_ui_end,
        .navigation_page = canopus_ui_navigation_page,
        .section = canopus_ui_section,
        .text = canopus_ui_text,
        .status_row = canopus_ui_status_row,
        .action_row = canopus_ui_action_row,
        .component = canopus_ui_component,
        .set_entry = set_entry,
    };
    const struct canopus_ui_backend_v1 backend = {
        .struct_size = sizeof(backend),
        .abi_major = CANOPUS_UI_ABI_MAJOR,
        .abi_minor = CANOPUS_UI_ABI_MINOR,
        .capabilities = CANOPUS_UI_CAP_NAVIGATION_HEADER |
                        (with_bar ? CANOPUS_UI_CAP_PROGRESS : 0u),
        .apply = apply,
    };

    module.ui = &ui;
    assert(canopus_ui_context_init(&page, &backend, NULL, dispatch, &page) == 0);
    assert(rh_manager_ui_register(&module) == 0);
    assert(entry.on_open(&module, &page, entry.user_data) == 0);
    activate("资源传输");
    expect_progress(NULL, -1);
    activate("开启接收");
    transfer.phase = RH_XFER_PHASE_RECEIVING;
    transfer.archive_bytes = 1000;
    activate("刷新状态");
    expect_progress("0%", with_bar ? 0 : -1);
    transfer.percent = 68;
    activate("刷新状态");
    expect_progress("68%", with_bar ? 68 : -1);
    transfer.percent = 150;
    activate("刷新状态");
    expect_progress("100%", with_bar ? 100 : -1);
    activate("取消传输");
    activate("确认取消");
    expect_progress(NULL, -1);
    activate("关闭接收");
    expect_progress(NULL, -1);
    assert(!receiving);
    rh_manager_ui_reset_data();
}

int main(void)
{
    check_receiver(0);
    check_receiver(1);
    puts("Band 10 receiver progress and legacy fallback passed");
    return 0;
}
