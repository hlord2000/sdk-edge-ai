#!/usr/bin/env python3
#
# Copyright (c) 2026 Nordic Semiconductor ASA
#
# SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
#
"""Decode a Memfault chunk carrying an nrf_edgeai_obsv CDR payload.

Two input modes:

1. Local chunk (the default) - decode a raw Memfault chunk dumped from UART
   or sniffed on the BLE link. Layout (single-chunk message):

       <chunk-header>  1 byte    Memfault chunk framing byte.
       <event-type>    1 byte    Event type marker (0x04 == CDR).
       <cbor-event>    N bytes   CBOR map with the event fields below.
       <crc>           2 bytes   CRC-16 trailer.

   For CDR events the CBOR event map has the following keys (per
   memfault-firmware-sdk serializer):

       2  event type tag (5 == CDR)
       3  event format version
       6  hardware version
       9  firmware version
       10 SDK type
       11 device id / serial
       4  CDR sub-map:
              1  schema version
              2  mimetype list
              3  collection reason
              4  raw payload (byte string)

2. Cloud fetch (--from-cloud) - pull a CDR payload directly from the
   Memfault REST API. The cloud strips the chunk/event envelope during
   ingest, so the downloaded bytes are the inner payload only.

   CAVEAT: as of 2026-04 the Memfault public API (api-docs.memfault.com)
   documents only *upload* endpoints for CDRs (POST /upload/... /Commit
   Custom Data Recording). The list and download endpoints used below
   are the UNDOCUMENTED ones the web UI consumes; they work today but
   Memfault may change them without notice. If that happens, run with
   --verbose, confirm which paths 404, and update the constants below.
   The official alternative is manual download via the Memfault web UI's
   per-CDR "Download" button, or asking Memfault support for a supported
   programmatic route.

The inner payload is the CBOR blob produced by
nrf_edgeai_obsv_memfault, with the schema:

    {
      "format_version": ...,
      "num_inferences": ...,
      "model": { "id": ..., "num_classes": ..., "version": ... },
      "metrics": [
        { "id": metric_id, "v": metric_version, "d": [[...], [...], ...] },
        ...
      ]
    }

Usage:
    # Local chunk (UART hexdump, file, or stdin)
    ./decode_obsv_chunk.py <hex-string>
    ./decode_obsv_chunk.py --file chunk.hex
    echo <hex> | ./decode_obsv_chunk.py -

    # From Memfault cloud. Auth options (pick one):
    #   a) Admin: MEMFAULT_ORG_TOKEN
    #   b) Any user: MEMFAULT_USER_EMAIL + MEMFAULT_USER_API_KEY
    # Plus MEMFAULT_ORG and MEMFAULT_PROJECT for both.
    ./decode_obsv_chunk.py --from-cloud --device model-stats-dev-nrf54lm20
    ./decode_obsv_chunk.py --from-cloud --device <SN> --limit 5
    ./decode_obsv_chunk.py --from-cloud --cdr-id 12345

Requires Python 3.9+ and `cbor2` (always), and `requests` (only for
--from-cloud). Install with: pip install cbor2 requests
"""

from __future__ import annotations

import argparse
import json
import os
import re
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Any

try:
    import cbor2
except ModuleNotFoundError:
    sys.exit("error: missing dependency 'cbor2'. Install with: pip install cbor2")


METRIC_NAMES = {
    2: "transition_matrix",
    3: "probs_distribution",
}

EVENT_TYPES = {
    2: "heartbeat",
    4: "cdr",
    5: "log",
    6: "trace",
}

DEFAULT_API_BASE = "https://api.memfault.com"
DEFAULT_REASON = "edgeai_observability"


# ---------------------------------------------------------------------------
# Shared payload decoding (used by both local and cloud modes)
# ---------------------------------------------------------------------------


def _decode_obsv_payload(payload: bytes, validate: bool = False) -> dict[str, Any]:
    """Decode the inner CBOR payload and annotate it.

    When `validate` is True, per-metric integrity checks are added to each
    metric entry (row_sums, row_sums_match_n, total_transitions,
    matches_n_minus_one). These are decoder-side assertions, not wire data.
    """
    decoded = cbor2.loads(payload)
    if not isinstance(decoded, dict):
        raise ValueError(
            f"observability payload is not a CBOR map (got {type(decoded).__name__})"
        )

    result: dict[str, Any] = {
        "format_version": decoded.get("format_version"),
        "num_inferences": decoded.get("num_inferences"),
        "model": decoded.get("model"),
        "metrics": [],
    }

    n = decoded.get("num_inferences")
    for metric in decoded.get("metrics", []):
        if not isinstance(metric, dict):
            continue
        mid = metric.get("id")
        data = metric.get("d") or []

        entry: dict[str, Any] = {
            "id": mid,
            "name": METRIC_NAMES.get(mid, f"unknown_{mid}"),
            "version": metric.get("v"),
            "shape": [len(data), len(data[0]) if data else 0],
            "data": data,
        }

        if validate:
            row_sums = [sum(row) for row in data if isinstance(row, list)]
            entry["row_sums"] = row_sums
            if mid == 3 and isinstance(n, int):
                # probs_distribution: every class histogram must total num_inferences.
                entry["row_sums_match_n"] = all(s == n for s in row_sums)
            if mid == 2 and isinstance(n, int):
                total = sum(row_sums)
                entry["total_transitions"] = total
                # First inference has no predecessor => (n - 1) transitions total.
                entry["matches_n_minus_one"] = total == max(n - 1, 0)

        result["metrics"].append(entry)

    return result


# ---------------------------------------------------------------------------
# Local chunk path
# ---------------------------------------------------------------------------


def _strip_hex(text: str) -> bytes:
    """Accept hex with whitespace, newlines, or a leading 0x; ignore the rest."""
    cleaned = re.sub(r"(?i)0x|\s+|:|,", "", text)
    if not cleaned:
        raise ValueError("empty hex input")
    if len(cleaned) % 2 != 0:
        raise ValueError(f"hex input has odd length ({len(cleaned)} chars)")
    try:
        return bytes.fromhex(cleaned)
    except ValueError as exc:
        raise ValueError(f"invalid hex characters: {exc}") from None


def _unwrap_chunk(raw: bytes) -> tuple[int, int, bytes, bytes]:
    """Split a single-chunk Memfault frame into (hdr, event_type, body, crc).

    The CRC is not verified here: the Memfault chunk protocol uses a CRC-16
    variant whose parameters differ across firmware-sdk versions. We treat the
    last 2 bytes as the trailer and leave integrity checking to the caller.
    """
    if len(raw) < 5:
        raise ValueError(f"chunk too short: {len(raw)} bytes")
    return raw[0], raw[1], raw[2:-2], raw[-2:]


def _decode_outer(event: Any, validate: bool = False) -> dict[str, Any]:
    """Pull the interesting fields out of the Memfault event map."""
    if not isinstance(event, dict):
        raise ValueError(f"outer CBOR is not a map (got {type(event).__name__})")

    cdr = event.get(4)
    if not isinstance(cdr, dict):
        raise ValueError("event has no CDR sub-map under key 4")

    payload = cdr.get(4)
    if not isinstance(payload, (bytes, bytearray)):
        raise ValueError("CDR sub-map has no payload byte string under key 4")

    outer = {
        "event_type": event.get(2),
        "event_format_version": event.get(3),
        "sdk_type": event.get(10),
        "firmware_version": event.get(9),
        "hardware_version": event.get(6),
        "device_id": bytes(event.get(11)).hex() if event.get(11) else None,
        "cdr": {
            "schema_version": cdr.get(1),
            "mimetypes": cdr.get(2),
            "collection_reason": cdr.get(3),
            "payload_size": len(payload),
        },
    }

    outer["cdr"]["payload_decoded"] = _decode_obsv_payload(
        bytes(payload), validate=validate
    )
    return outer


def decode_chunk(raw: bytes, validate: bool = False) -> dict[str, Any]:
    header, event_type, body, crc = _unwrap_chunk(raw)
    try:
        event = cbor2.loads(body)
    except cbor2.CBORDecodeError as exc:
        raise ValueError(f"outer CBOR decode failed: {exc}") from None

    return {
        "source": "local_chunk",
        "chunk_total_bytes": len(raw),
        "chunk_header_byte": f"0x{header:02x}",
        "event_type": {
            "value": event_type,
            "name": EVENT_TYPES.get(event_type, f"unknown_{event_type}"),
        },
        "chunk_crc_trailer": crc.hex(),
        "event": _decode_outer(event, validate=validate),
    }


def _read_hex_input(args: argparse.Namespace) -> str:
    if args.file:
        return Path(args.file).read_text()
    if args.hex == "-":
        return sys.stdin.read()
    if args.hex:
        return args.hex
    if not sys.stdin.isatty():
        text = sys.stdin.read()
        if text.strip():
            return text
    raise SystemExit(
        "error: provide a hex chunk as an argument, via --file, on stdin, "
        "or use --from-cloud"
    )


# ---------------------------------------------------------------------------
# Cloud fetch path
# ---------------------------------------------------------------------------


@dataclass
class CloudConfig:
    org: str
    project: str
    api_base: str = DEFAULT_API_BASE
    # Exactly one of these auth paths is populated:
    org_token: str | None = None
    user_email: str | None = None
    user_api_key: str | None = None


def _cloud_config(args: argparse.Namespace) -> CloudConfig:
    org_token = args.org_token or os.environ.get("MEMFAULT_ORG_TOKEN")
    user_email = args.user_email or os.environ.get("MEMFAULT_USER_EMAIL")
    user_api_key = args.user_api_key or os.environ.get("MEMFAULT_USER_API_KEY")
    org = args.org or os.environ.get("MEMFAULT_ORG")
    project = args.project or os.environ.get("MEMFAULT_PROJECT")
    api_base = (
        args.api_base or os.environ.get("MEMFAULT_API_BASE") or DEFAULT_API_BASE
    ).rstrip("/")

    has_org_token = bool(org_token)
    has_user_auth = bool(user_email and user_api_key)
    if not (has_org_token or has_user_auth):
        raise SystemExit(
            "error: missing Memfault auth. Provide either:\n"
            "  - MEMFAULT_ORG_TOKEN (or --org-token), OR\n"
            "  - MEMFAULT_USER_EMAIL + MEMFAULT_USER_API_KEY "
            "(or --user-email + --user-api-key)"
        )
    if has_org_token and has_user_auth:
        raise SystemExit(
            "error: pass either an org token or user-email+user-api-key, not both"
        )

    missing = [
        name
        for name, value in (
            ("--org / MEMFAULT_ORG", org),
            ("--project / MEMFAULT_PROJECT", project),
        )
        if not value
    ]
    if missing:
        raise SystemExit("error: missing Memfault config: " + ", ".join(missing))

    return CloudConfig(
        org=org,
        project=project,
        api_base=api_base,
        org_token=org_token,
        user_email=user_email if has_user_auth else None,
        user_api_key=user_api_key if has_user_auth else None,
    )


def _cloud_session(cfg: CloudConfig):
    try:
        import requests
    except ModuleNotFoundError:
        raise SystemExit(
            "error: --from-cloud needs the 'requests' package. "
            "Install with: pip install requests"
        )
    session = requests.Session()
    session.headers.update({"Accept": "application/json"})
    if cfg.org_token:
        session.headers["Memfault-Organization-Token"] = cfg.org_token
    else:
        # User-scoped auth: HTTP Basic with email:user_api_key.
        session.auth = (cfg.user_email, cfg.user_api_key)
    return session


_VERBOSE = False


def _log_verbose(msg: str) -> None:
    if _VERBOSE:
        print(msg, file=sys.stderr)


def _cloud_get(session, url: str, params: dict | None = None, raw: bool = False):
    """GET a Memfault API URL. Retries once with underscore-style path if the
    dash-style endpoint returns 404, since Memfault has used both conventions.
    Returns parsed JSON (raw=False) or the raw response (raw=True).
    """
    _log_verbose(f"GET {url} params={params}")
    response = session.get(url, params=params, timeout=60)
    if response.status_code == 404 and "custom-data-recordings" in url:
        alt = url.replace("custom-data-recordings", "custom_data_recordings")
        _log_verbose(f"  404; retrying with underscore form: {alt}")
        response = session.get(alt, params=params, timeout=60)
    if response.status_code != 200:
        body = response.text[:500]
        raise SystemExit(
            f"error: Memfault API {response.status_code} for {response.url}\n{body}"
        )
    if raw:
        _log_verbose(f"  -> {len(response.content)} bytes binary")
        return response
    try:
        payload = response.json()
    except ValueError as exc:
        raise SystemExit(f"error: Memfault API returned non-JSON: {exc}") from None
    _log_verbose(f"  -> JSON: {json.dumps(payload, default=str)[:800]}")
    return payload


def _cdr_list_url(cfg: CloudConfig, device: str) -> str:
    return (
        f"{cfg.api_base}/api/v0/organizations/{cfg.org}"
        f"/projects/{cfg.project}/devices/{device}/custom-data-recordings"
    )


def _unwrap_paginated(payload: Any) -> list[Any]:
    """Memfault APIs return either {"data": [...]} or a bare list."""
    if isinstance(payload, list):
        return payload
    if isinstance(payload, dict) and isinstance(payload.get("data"), list):
        return payload["data"]
    raise SystemExit(
        f"error: unexpected list payload shape: {json.dumps(payload)[:400]}"
    )


def _unwrap_single(payload: Any) -> dict[str, Any]:
    if (
        isinstance(payload, dict)
        and "data" in payload
        and isinstance(payload["data"], dict)
    ):
        return payload["data"]
    if isinstance(payload, dict):
        return payload
    raise SystemExit(
        f"error: unexpected single-item payload: {json.dumps(payload)[:400]}"
    )


DOWNLOAD_URL_KEYS = (
    "data_url",
    "download_url",
    "url",
    "raw_url",
    "payload_url",
    "presigned_url",
)

# Empirically-verified (but officially UNDOCUMENTED) Memfault CDR endpoints:
#
#   list:     GET /api/v0/.../devices/{sn}/custom-data-recordings      (plural)
#   download: GET /api/v0/.../custom-data-recording/{id}/download      (singular)
#
# See the module docstring for the caveat. The small fallback sweep below is
# kept so that if Memfault renames a path, --verbose shows the new shape.
_PRIMARY_RESOURCE = "custom-data-recording"
_PRIMARY_SUFFIX = "/download"
_FALLBACK_RESOURCES = ("custom-data-recordings", "custom_data_recording")
_FALLBACK_SUFFIXES = ("/download", "/data", "/raw", "")


def _looks_like_binary(content_type: str) -> bool:
    ct = content_type.lower()
    return not any(k in ct for k in ("json", "text/", "html"))


def _try_download_via_url(session, url: str) -> bytes | None:
    """GET url accepting binary. Returns bytes on 200-binary, None on 404.
    Follows an embedded JSON {url/download_url/...} once if that's what comes back."""
    _log_verbose(f"try download: {url}")
    response = session.get(
        url,
        timeout=120,
        headers={"Accept": "application/octet-stream, */*"},
    )
    if response.status_code == 404:
        return None
    if response.status_code != 200:
        _log_verbose(f"  -> HTTP {response.status_code}: {response.text[:200]}")
        return None
    content_type = response.headers.get("Content-Type", "")
    if _looks_like_binary(content_type):
        _log_verbose(f"  -> {len(response.content)} binary bytes ({content_type})")
        return response.content
    # Might be JSON wrapping a signed download URL.
    try:
        payload = response.json()
    except ValueError:
        _log_verbose(f"  -> non-JSON text, treating as payload ({content_type})")
        return response.content
    _log_verbose(f"  -> JSON wrapper: {json.dumps(payload, default=str)[:400]}")
    wrapper = payload.get("data") if isinstance(payload, dict) else payload
    if isinstance(wrapper, dict):
        for key in DOWNLOAD_URL_KEYS:
            signed = wrapper.get(key)
            if signed:
                _log_verbose(f"  following wrapper['{key}'] -> {signed}")
                follow = session.get(signed, timeout=120)
                if follow.status_code == 200:
                    return follow.content
                _log_verbose(f"    follow HTTP {follow.status_code}")
    return None


def _download_cdr_bytes(
    session, cfg: CloudConfig, cdr_id: int | str, device: str | None
) -> bytes:
    """Fetch a CDR's raw bytes. Uses the verified primary URL first and falls
    back to a small set of alternates if that ever 404s.
    """
    base = f"{cfg.api_base}/api/v0/organizations/{cfg.org}/projects/{cfg.project}"
    candidates: list[str] = [
        f"{base}/{_PRIMARY_RESOURCE}/{cdr_id}{_PRIMARY_SUFFIX}",
    ]
    for resource in _FALLBACK_RESOURCES:
        for suffix in _FALLBACK_SUFFIXES:
            candidates.append(f"{base}/{resource}/{cdr_id}{suffix}")
            if device:
                candidates.append(
                    f"{base}/devices/{device}/{resource}/{cdr_id}{suffix}"
                )

    attempted: list[str] = []
    for url in candidates:
        if url in attempted:
            continue
        attempted.append(url)
        data = _try_download_via_url(session, url)
        if data is not None:
            return data

    raise SystemExit(
        "error: could not locate a download URL for CDR id "
        f"{cdr_id}. All probe paths returned 404.\n"
        "       Tried:\n         " + "\n         ".join(attempted)
    )


def _count_cloud(args: argparse.Namespace) -> dict[str, Any]:
    """List-only: hit the list endpoint with per_page=1 and read total_count
    from the paging block. One GET, no downloads.
    """
    if not args.device:
        raise SystemExit("error: --count requires --device")
    cfg = _cloud_config(args)
    session = _cloud_session(cfg)
    params: dict[str, Any] = {"per_page": 1}
    if args.reason:
        params["collection_reason"] = args.reason
    payload = _cloud_get(session, _cdr_list_url(cfg, args.device), params=params)
    paging = payload.get("paging") if isinstance(payload, dict) else None
    if not isinstance(paging, dict) or "total_count" not in paging:
        raise SystemExit(
            f"error: list response has no paging.total_count: "
            f"{json.dumps(payload, default=str)[:400]}"
        )
    return {
        "device": args.device,
        "reason": args.reason or None,
        "total_count": paging["total_count"],
    }


def _fetch_cloud(args: argparse.Namespace) -> list[dict[str, Any]]:
    cfg = _cloud_config(args)
    session = _cloud_session(cfg)

    if args.cdr_id:
        # No list metadata; fabricate a stub so _decode_cloud_item still works.
        raw = _download_cdr_bytes(session, cfg, args.cdr_id, device=args.device)
        stub = {"id": args.cdr_id}
        return [
            _decode_cloud_item(
                stub, raw, device_hint=args.device, validate=args.validate
            )
        ]

    if not args.device:
        raise SystemExit("error: --from-cloud requires either --device or --cdr-id")

    params = {"per_page": args.limit, "order_by": "-created_date"}
    if args.reason:
        params["collection_reason"] = args.reason

    items = _unwrap_paginated(
        _cloud_get(session, _cdr_list_url(cfg, args.device), params=params)
    )
    items = items[: args.limit]

    results: list[dict[str, Any]] = []
    for summary in items:
        cdr_id = summary.get("id")
        if cdr_id is None:
            raise SystemExit(
                f"error: list item missing 'id': {json.dumps(summary)[:400]}"
            )
        raw = _download_cdr_bytes(session, cfg, cdr_id, device=args.device)
        results.append(
            _decode_cloud_item(
                summary, raw, device_hint=args.device, validate=args.validate
            )
        )
    return results


def _decode_cloud_item(
    item: dict[str, Any],
    raw: bytes,
    device_hint: str | None = None,
    validate: bool = False,
) -> dict[str, Any]:
    device_value = item.get("device")
    if isinstance(device_value, dict):
        device_value = device_value.get("device_serial") or device_value.get("serial")
    return {
        "source": "memfault_cloud",
        "cdr": {
            "id": item.get("id"),
            # Memfault's CDR list uses 'reason', 'start_time', 'end_time';
            # older/other endpoints may use 'collection_reason', 'created_date'.
            "reason": item.get("reason") or item.get("collection_reason"),
            "start_time": item.get("start_time") or item.get("created_date"),
            "end_time": item.get("end_time"),
            "mimetypes": item.get("mimetypes"),
            "size_bytes": item.get("size_bytes") or len(raw),
            "device": device_value or device_hint,
        },
        "payload_decoded": _decode_obsv_payload(raw, validate=validate),
    }


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------


def _build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description=(
            "Decode an nrf_edgeai_obsv CDR payload, either from a "
            "locally captured Memfault chunk or directly from the Memfault cloud."
        ),
        allow_abbrev=False,
    )
    # Local mode inputs.
    parser.add_argument(
        "hex",
        nargs="?",
        help="Hex-encoded chunk (local mode). Use '-' to read from stdin.",
    )
    parser.add_argument(
        "--file",
        "-f",
        help="Read the hex chunk from a file instead of argv/stdin.",
    )

    # Cloud mode.
    parser.add_argument(
        "--from-cloud",
        action="store_true",
        help="Fetch CDRs from the Memfault REST API instead of decoding local hex.",
    )
    parser.add_argument(
        "--device",
        help="Device serial (used with --from-cloud).",
    )
    parser.add_argument(
        "--cdr-id",
        help="Specific CDR id (used with --from-cloud). Mutually exclusive with --device.",
    )
    parser.add_argument(
        "--limit",
        type=int,
        default=1,
        help="Number of most-recent CDRs to fetch (default: 1).",
    )
    parser.add_argument(
        "--reason",
        default=DEFAULT_REASON,
        help=(
            f"Filter by collection_reason. Default: {DEFAULT_REASON!r}. "
            "Pass an empty string to disable filtering."
        ),
    )
    parser.add_argument(
        "--count",
        action="store_true",
        help=(
            "List-only mode: print how many CDRs match --device (+--reason) "
            "and exit, without downloading payloads. Implies --from-cloud."
        ),
    )

    # Memfault config. Each falls back to MEMFAULT_* env vars.
    parser.add_argument("--org", help="Overrides MEMFAULT_ORG (org slug).")
    parser.add_argument("--project", help="Overrides MEMFAULT_PROJECT (project slug).")
    parser.add_argument(
        "--api-base",
        help=f"Overrides MEMFAULT_API_BASE (default: {DEFAULT_API_BASE}).",
    )

    # Auth: use either an Organization Auth Token (admin-only) or a personal
    # User API Key + email (any user; scoped to your permissions).
    parser.add_argument(
        "--org-token",
        help="Organization Auth Token (admin). Overrides MEMFAULT_ORG_TOKEN.",
    )
    parser.add_argument(
        "--user-email",
        help="Your Memfault login email (user-auth). Overrides MEMFAULT_USER_EMAIL.",
    )
    parser.add_argument(
        "--user-api-key",
        help="Personal User API Key (user-auth). Overrides MEMFAULT_USER_API_KEY.",
    )
    parser.add_argument(
        "--verbose",
        "-v",
        action="store_true",
        help="Print each HTTP request/response (to stderr) for debugging.",
    )

    # Output.
    parser.add_argument(
        "--output",
        "-o",
        help="Write JSON output to FILE instead of stdout.",
    )
    parser.add_argument(
        "--jsonl",
        action="store_true",
        help=(
            "Emit JSON Lines (one record per line, no outer wrapper). "
            "Handy for pandas.read_json(lines=True), jq -c, and concat."
        ),
    )
    parser.add_argument(
        "--validate",
        action="store_true",
        help=(
            "Add decoder-side integrity checks to each metric entry "
            "(row_sums, row_sums_match_n, total_transitions, "
            "matches_n_minus_one). Off by default."
        ),
    )
    return parser


def _write_output(records: list[dict[str, Any]], args: argparse.Namespace) -> None:
    """Serialise `records` as either pretty JSON or JSON Lines, to stdout or a file."""
    if args.jsonl:
        lines = [json.dumps(r, default=str) + "\n" for r in records]
        text = "".join(lines)
    elif len(records) == 1:
        text = json.dumps(records[0], indent=2, default=str) + "\n"
    else:
        text = (
            json.dumps(
                {"count": len(records), "results": records},
                indent=2,
                default=str,
            )
            + "\n"
        )

    if args.output:
        Path(args.output).write_text(text)
        _log_verbose(
            f"wrote {len(records)} record(s) "
            f"({'jsonl' if args.jsonl else 'json'}) to {args.output}"
        )
    else:
        sys.stdout.write(text)


def main() -> int:
    args = _build_parser().parse_args()
    global _VERBOSE
    _VERBOSE = args.verbose

    try:
        if args.count:
            records = [_count_cloud(args)]
        elif args.from_cloud:
            if args.device and args.cdr_id:
                print(
                    "error: --device and --cdr-id are mutually exclusive",
                    file=sys.stderr,
                )
                return 2
            records = _fetch_cloud(args)
        else:
            raw = _strip_hex(_read_hex_input(args))
            records = [decode_chunk(raw, validate=args.validate)]
    except (ValueError, cbor2.CBORDecodeError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1

    _write_output(records, args)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
