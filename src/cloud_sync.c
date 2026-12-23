#include "cloud_sync.h"
#include "bank.h"
#include "protocol.h"
#include "log.h"

#include <ctype.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#else
#include <curl/curl.h>
#endif

#define SEAL_SYNC_URL "https://tkhvtygzsdxynxvapqvs.supabase.co/functions/v1/seal-bot-sync"
#define SEAL_SYNC_INTERVAL (12 * 60 * 60)
#define SEAL_SYNC_RETRY 300
#define SEAL_SYNC_TIMEOUT 120
#define SEAL_SYNC_JSON_SIZE 2097152
#define SEAL_BANK_SYNC_DEBOUNCE 30
#define SEAL_SYNC_HUNT_LIMIT 500

static time_t next_sync_at;
static time_t refresh_deadline;
static int refresh_pending;
static uint64_t last_bank_revision;
static time_t next_bank_sync_at;

static int appendf(char *dst, size_t cap, size_t *used, const char *fmt, ...)
{
    va_list ap;
    int n;
    if (*used >= cap) return 0;
    va_start(ap, fmt);
    n = vsnprintf(dst + *used, cap - *used, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= cap - *used) return 0;
    *used += (size_t)n;
    return 1;
}

static int append_json_string(char *dst, size_t cap, size_t *used, const char *s)
{
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    if (!appendf(dst, cap, used, "\"")) return 0;
    for (; *p; ++p) {
        if (*p == '"' || *p == '\\') {
            if (!appendf(dst, cap, used, "\\%c", *p)) return 0;
        } else if (*p < 0x20) {
            if (!appendf(dst, cap, used, "\\u%04x", (unsigned)*p)) return 0;
        } else if (!appendf(dst, cap, used, "%c", *p)) return 0;
    }
    return appendf(dst, cap, used, "\"");
}

#ifdef _WIN32
static int post_json(const char *token, const char *body)
{
    HINTERNET session = NULL, connect = NULL, request = NULL;
    DWORD status = 0, status_size = sizeof(status);
    wchar_t token_w[300], headers[512];
    BOOL ok = FALSE;
    char auth[400];
    int result = 0;

    if (snprintf(auth, sizeof(auth), "Authorization: Bearer %s\r\nContent-Type: application/json\r\n", token) >= (int)sizeof(auth))
        return 0;
    if (MultiByteToWideChar(CP_UTF8, 0, auth, -1, headers, (int)(sizeof(headers)/sizeof(headers[0]))) <= 0)
        return 0;
    session = WinHttpOpen(L"SealBot/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                          WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) goto done;
    WinHttpSetTimeouts(session, 5000, 5000, 5000, 10000);
    connect = WinHttpConnect(session, L"tkhvtygzsdxynxvapqvs.supabase.co",
                             INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!connect) goto done;
    request = WinHttpOpenRequest(connect, L"POST", L"/functions/v1/seal-bot-sync",
                                 NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                 WINHTTP_FLAG_SECURE);
    if (!request) goto done;
    ok = WinHttpSendRequest(request, headers, (DWORD)-1L, (LPVOID)body,
                            (DWORD)strlen(body), (DWORD)strlen(body), 0);
    if (!ok || !WinHttpReceiveResponse(request, NULL)) goto done;
    if (WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size,
                            WINHTTP_NO_HEADER_INDEX))
        result = status >= 200 && status < 300;
done:
    if (request) WinHttpCloseHandle(request);
    if (connect) WinHttpCloseHandle(connect);
    if (session) WinHttpCloseHandle(session);
    (void)token_w;
    return result;
}
#else
static int post_json(const char *token, const char *body)
{
    CURL *curl = curl_easy_init();
    struct curl_slist *headers = NULL;
    char auth[400];
    long status = 0;
    CURLcode rc;
    int result = 0;
    if (!curl) return 0;
    if (snprintf(auth, sizeof(auth), "Authorization: Bearer %s", token) >= (int)sizeof(auth)) {
        curl_easy_cleanup(curl);
        return 0;
    }
    headers = curl_slist_append(headers, auth);
    headers = curl_slist_append(headers, "Content-Type: application/json");
    curl_easy_setopt(curl, CURLOPT_URL, SEAL_SYNC_URL);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)strlen(body));
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 12L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    rc = curl_easy_perform(curl);
    if (rc == CURLE_OK) {
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
        result = status >= 200 && status < 300;
    }
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return result;
}
#endif

static int send_snapshot(Connection *c)
{
    char *json;
    size_t used = 0, i, hunt_count;
    CloudHuntReport hunts[SEAL_SYNC_HUNT_LIMIT];
    int ok = 0;

    json = (char *)malloc(SEAL_SYNC_JSON_SIZE);
    if (!json) return 0;
    if (!appendf(json, SEAL_SYNC_JSON_SIZE, &used,
                 "{\"game_name\":") ||
        !append_json_string(json, SEAL_SYNC_JSON_SIZE, &used, c->player.name) ||
        !appendf(json, SEAL_SYNC_JSON_SIZE, &used,
                 ",\"alliance_id\":%u,\"members\":[", c->RoleAlliance.Channel))
        goto done;

    for (i = 0; i < c->alliance_member.count; ++i) {
        const AllianceMember *m = &c->alliance_member.member[i];
        if (!m->name[0]) continue;
        if (used && json[used - 1] != '[' && !appendf(json, SEAL_SYNC_JSON_SIZE, &used, ",")) goto done;
        if (!appendf(json, SEAL_SYNC_JSON_SIZE, &used,
                     "{\"name\":") ||
            !append_json_string(json, SEAL_SYNC_JSON_SIZE, &used, m->name) ||
            !appendf(json, SEAL_SYNC_JSON_SIZE, &used,
                     ",\"user_id\":\"%" PRId64 "\",\"head_id\":%u,\"rank\":%u,"
                     ",\"power\":\"%" PRIu64 "\",\"kills\":\"%" PRIu64 "\",\"logout_time\":%" PRId64 "}",
                     m->user_id, m->head, m->rank, m->power, m->troop_kill_num, m->logout_time))
            goto done;
    }
    if (!appendf(json, SEAL_SYNC_JSON_SIZE, &used, "],\"hunts\":[")) goto done;

    hunt_count = BankGetCloudHunts(hunts, SEAL_SYNC_HUNT_LIMIT);
    for (i = 0; i < hunt_count; ++i) {
        if (i && !appendf(json, SEAL_SYNC_JSON_SIZE, &used, ",")) goto done;
        if (!appendf(json, SEAL_SYNC_JSON_SIZE, &used,
                     "{\"serial\":%u,\"player_name\":", hunts[i].serial) ||
            !append_json_string(json, SEAL_SYNC_JSON_SIZE, &used, hunts[i].player_name) ||
            !appendf(json, SEAL_SYNC_JSON_SIZE, &used,
                     ",\"monster_id\":%u,\"level\":%u,\"result\":%u,"
                     "\"hits\":%u,\"timestamp\":%" PRId64 "}",
                     hunts[i].monster_id, hunts[i].level, hunts[i].result,
                     hunts[i].hits, hunts[i].timestamp))
            goto done;
    }
    if (!appendf(json, SEAL_SYNC_JSON_SIZE, &used, "]")) goto done;
    if (!BankAppendCloudJson(json, SEAL_SYNC_JSON_SIZE, &used)) goto done;
    if (!appendf(json, SEAL_SYNC_JSON_SIZE, &used, "}")) goto done;

    ok = post_json(c->bot.cloud_sync_token, json);
    if (ok) {
        last_bank_revision = BankGetCloudRevision();
        LOGI("[CLOUD] Roster, %u hunt records and bank ledger synchronized.\n", (unsigned)hunt_count);
    }
    else
        LOGE("[CLOUD] Sync failed; retry scheduled. Check token and internet connection.\n");
done:
    free(json);
    return ok;
}

void SealCloudSyncTick(Connection *c)
{
    time_t now;
    if (!c || !c->bot.cloud_sync_token[0] || !c->player.name[0] ||
        !c->RoleAlliance.Channel) return;
    now = time(NULL);

    if (!refresh_pending && now >= next_bank_sync_at &&
        BankGetCloudRevision() != last_bank_revision) {
        if (c->alliance_member.data_finished && c->alliance_member.count > 0) {
            if (send_snapshot(c)) next_bank_sync_at = now + SEAL_BANK_SYNC_DEBOUNCE;
            else next_bank_sync_at = now + SEAL_SYNC_RETRY;
        }
        return;
    }

    if (refresh_pending) {
        if (c->alliance_member.data_finished) {
            if (send_snapshot(c)) next_sync_at = now + SEAL_SYNC_INTERVAL;
            else next_sync_at = now + SEAL_SYNC_RETRY;
            refresh_pending = 0;
        } else if (now >= refresh_deadline) {
            LOGE("[CLOUD] Alliance roster refresh timed out; retry in five minutes.\n");
            refresh_pending = 0;
            next_sync_at = now + SEAL_SYNC_RETRY;
        }
        return;
    }

    if (now < next_sync_at) return;
    if (!c->alliance_member.data_finished || c->alliance_member.count == 0) return;

    if (next_sync_at == 0) {
        if (send_snapshot(c)) next_sync_at = now + SEAL_SYNC_INTERVAL;
        else next_sync_at = now + SEAL_SYNC_RETRY;
        return;
    }

    c->alliance_member.count = 0;
    c->alliance_member.recv_index = 0;
    c->alliance_member.data_finished = 0;
    RequestAllianceMemberInfo(c);
    refresh_pending = 1;
    refresh_deadline = now + SEAL_SYNC_TIMEOUT;
}
