#include "proto/filters.h"

#include <string.h>

void vci_filter_set_init(vci_filter_set_t *set)
{
    memset(set, 0, sizeof(*set));
    set->next_id = 1u;
}

bool vci_filter_bytes_match(const uint8_t *mask, uint8_t mask_len, const uint8_t *pattern,
                            const uint8_t *data, uint32_t len)
{
    if (len < mask_len) {
        return false;
    }
    for (uint8_t i = 0; i < mask_len; ++i) {
        if ((uint8_t)(data[i] & mask[i]) != (uint8_t)(pattern[i] & mask[i])) {
            return false;
        }
    }
    return true;
}

j2534_status_t vci_filter_add(vci_filter_set_t *set, j2534_filter_type_t type,
                              uint32_t tx_flags, const uint8_t *mask, uint8_t mask_len,
                              const uint8_t *pattern, uint8_t pattern_len,
                              const uint8_t *flow_control, uint8_t flow_control_len,
                              uint32_t *out_id)
{
    if (set == NULL || mask == NULL || pattern == NULL || out_id == NULL) {
        return J2534_ERR_NULL_PARAMETER;
    }
    if (mask_len == 0u || mask_len > VCI_FILTER_MAX_LEN || pattern_len > VCI_FILTER_MAX_LEN) {
        return J2534_ERR_INVALID_MSG;
    }
    if (mask_len != pattern_len) {
        return J2534_ERR_INVALID_MSG; /* J2534: длины mask и pattern должны совпадать */
    }
    if (type == J2534_FILTER_FLOW_CONTROL) {
        if (flow_control == NULL || flow_control_len == 0u ||
            flow_control_len > VCI_FILTER_MAX_LEN) {
            return J2534_ERR_INVALID_MSG;
        }
    } else if (flow_control_len != 0u) {
        return J2534_ERR_INVALID_MSG; /* FC-сообщение допустимо только у FLOW_CONTROL */
    }

    /* J2534 требует уникальности пары mask/pattern в пределах канала. */
    for (uint32_t i = 0; i < VCI_MAX_FILTERS_PER_CHANNEL; ++i) {
        const vci_filter_t *f = &set->items[i];
        if (!f->used || f->type != type || f->mask_len != mask_len) {
            continue;
        }
        if (memcmp(f->mask, mask, mask_len) == 0 && memcmp(f->pattern, pattern, pattern_len) == 0) {
            return J2534_ERR_NOT_UNIQUE;
        }
    }

    for (uint32_t i = 0; i < VCI_MAX_FILTERS_PER_CHANNEL; ++i) {
        vci_filter_t *f = &set->items[i];
        if (f->used) {
            continue;
        }
        memset(f, 0, sizeof(*f));
        f->used = true;
        f->id = set->next_id++;
        f->type = type;
        f->tx_flags = tx_flags;
        memcpy(f->mask, mask, mask_len);
        f->mask_len = mask_len;
        memcpy(f->pattern, pattern, pattern_len);
        f->pattern_len = pattern_len;
        if (flow_control_len != 0u) {
            memcpy(f->flow_control, flow_control, flow_control_len);
            f->flow_control_len = flow_control_len;
        }
        *out_id = f->id;
        return J2534_STATUS_NOERROR;
    }
    return J2534_ERR_EXCEEDED_LIMIT;
}

j2534_status_t vci_filter_remove(vci_filter_set_t *set, uint32_t id)
{
    if (set == NULL) {
        return J2534_ERR_NULL_PARAMETER;
    }
    for (uint32_t i = 0; i < VCI_MAX_FILTERS_PER_CHANNEL; ++i) {
        if (set->items[i].used && set->items[i].id == id) {
            memset(&set->items[i], 0, sizeof(set->items[i]));
            return J2534_STATUS_NOERROR;
        }
    }
    return J2534_ERR_INVALID_FILTER_ID;
}

void vci_filter_clear(vci_filter_set_t *set)
{
    const uint32_t next = set->next_id;
    memset(set->items, 0, sizeof(set->items));
    set->next_id = next; /* идентификаторы не переиспользуем */
}

uint32_t vci_filter_count(const vci_filter_set_t *set)
{
    uint32_t n = 0u;
    for (uint32_t i = 0; i < VCI_MAX_FILTERS_PER_CHANNEL; ++i) {
        if (set->items[i].used) {
            n++;
        }
    }
    return n;
}

vci_filter_result_t vci_filter_match(vci_filter_set_t *set, const uint8_t *data, uint32_t len,
                                     const vci_filter_t **out_filter)
{
    if (out_filter != NULL) {
        *out_filter = NULL;
    }
    if (set == NULL || data == NULL) {
        return VCI_FILTER_RESULT_NO_MATCH;
    }

    /* BLOCK проверяется первым: он перекрывает любой PASS. */
    for (uint32_t i = 0; i < VCI_MAX_FILTERS_PER_CHANNEL; ++i) {
        vci_filter_t *f = &set->items[i];
        if (!f->used || f->type != J2534_FILTER_BLOCK) {
            continue;
        }
        if (vci_filter_bytes_match(f->mask, f->mask_len, f->pattern, data, len)) {
            f->hits++;
            return VCI_FILTER_RESULT_BLOCK;
        }
    }

    /* FLOW_CONTROL важнее PASS: он определяет обработку ISO-TP. */
    for (uint32_t i = 0; i < VCI_MAX_FILTERS_PER_CHANNEL; ++i) {
        vci_filter_t *f = &set->items[i];
        if (!f->used || f->type != J2534_FILTER_FLOW_CONTROL) {
            continue;
        }
        if (vci_filter_bytes_match(f->mask, f->mask_len, f->pattern, data, len)) {
            f->hits++;
            if (out_filter != NULL) {
                *out_filter = f;
            }
            return VCI_FILTER_RESULT_FLOW_CONTROL;
        }
    }

    for (uint32_t i = 0; i < VCI_MAX_FILTERS_PER_CHANNEL; ++i) {
        vci_filter_t *f = &set->items[i];
        if (!f->used || f->type != J2534_FILTER_PASS) {
            continue;
        }
        if (vci_filter_bytes_match(f->mask, f->mask_len, f->pattern, data, len)) {
            f->hits++;
            if (out_filter != NULL) {
                *out_filter = f;
            }
            return VCI_FILTER_RESULT_PASS;
        }
    }

    return VCI_FILTER_RESULT_NO_MATCH;
}

const vci_filter_t *vci_filter_find_flow_control_for_tx(const vci_filter_set_t *set,
                                                        const uint8_t *data, uint32_t len)
{
    if (set == NULL || data == NULL) {
        return NULL;
    }
    for (uint32_t i = 0; i < VCI_MAX_FILTERS_PER_CHANNEL; ++i) {
        const vci_filter_t *f = &set->items[i];
        if (!f->used || f->type != J2534_FILTER_FLOW_CONTROL) {
            continue;
        }
        if (len < f->flow_control_len) {
            continue;
        }
        if (memcmp(f->flow_control, data, f->flow_control_len) == 0) {
            return f;
        }
    }
    return NULL;
}
