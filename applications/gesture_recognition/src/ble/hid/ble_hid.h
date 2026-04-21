/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

/**
 *
 * @defgroup ble_hid Bluetooth HID interface
 * @{
 * @ingroup ble
 *
 *
 */
#ifndef __BLE_HID_H__
#define __BLE_HID_H__

#include "../ble_common.h"
#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @brief Supported HID keys to emulate keyboard
 */
typedef enum {
	BLE_HID_KEY_ARROW_LEFT = 0,
	BLE_HID_KEY_ARROW_RIGHT,
	BLE_HID_KEY_F5,
	BLE_HID_KEY_ESC,
	BLE_HID_KEY_MEDIA_PREV_TRACK,
	BLE_HID_KEY_MEDIA_NEXT_TRACK,
	BLE_HID_KEY_MEDIA_PLAY_PAUSE,
	BLE_HID_KEY_MEDIA_MUTE,
	BLE_HID_KEY_MEDIA_VOLUME_UP,
	BLE_HID_KEY_MEDIA_VOLUME_DOWN,

	BLE_HID_KEYS_count
} ble_hid_key_t;

/**
 * @brief Button IDs used by BLE HID passkey confirmation flow
 *
 * IDs are zero-based and correspond to sw0/sw1/sw2/sw3 aliases in the button module.
 */
#if defined(CONFIG_SOC_SERIES_NRF54H) || defined(CONFIG_SOC_SERIES_NRF54L)
#define BLE_HID_BUTTON_ID_PAIRING_CONFIRM 2
#define BLE_HID_BUTTON_ID_PAIRING_REJECT  3
#else
#define BLE_HID_BUTTON_ID_PAIRING_CONFIRM 3
#define BLE_HID_BUTTON_ID_PAIRING_REJECT  4
#endif

/**
 * @brief Initialize BLE HID profile and start advertising
 *
 * @param cb        Connection callback @ref ble_connection_cb_t
 *
 * @return Operation status, 0 for success
 */
int ble_hid_init(ble_connection_cb_t cb);

/**
 * @brief Send keyboard key via HID profile
 *
 * @param key       Keyboard key @ref ble_hid_key_t
 *
 * @return Operation status, 0 for success
 */
int ble_hid_send_key(ble_hid_key_t key);

/**
 * @brief Check if a pairing confirmation request is pending
 *
 * During the pairing process with MITM (Man-in-the-Middle) protection,
 * the remote device may request passkey confirmation. This function checks
 * whether such a confirmation request is currently awaiting a user decision.
 *
 * @retval true   A pairing confirmation request is pending
 * @retval false  No pairing confirmation request is pending
 */
bool ble_hid_pairing_confirmation_pending(void);

/**
 * @brief Accept or reject a pending pairing confirmation request
 *
 * This function should be called in response to a pending pairing
 * confirmation request (see @ref ble_hid_pairing_confirmation_pending).
 * If no confirmation request is pending, the function returns an error.
 *
 * @param accept  true to confirm the pairing, false to reject it
 * @return Operation status, 0 for success
 * @retval -EAGAIN No pairing confirmation request is pending
 */
int ble_hid_confirm_pairing(bool accept);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __BLE_HID_H__ */

/**
 * @}
 */
