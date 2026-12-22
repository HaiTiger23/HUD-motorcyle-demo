#include "../companion_ui_internal.h"

namespace hud_ui {
uint64_t noticeFingerprint(const phone::Notice& notice) {
    // Source date distinguishes a fresh identical message from an old row
    // replayed under a new ANCS UID. Without a date, don't guess across sessions.
    if(!phone::notificationDateKey(notice.date)) return 0;
    uint64_t hash=14695981039346656037ULL;
    const char* fields[]={notice.app,notice.date,notice.title,notice.message};
    for(const char* field:fields) {
        for(const unsigned char* p=reinterpret_cast<const unsigned char*>(field);*p;++p) { hash^=*p; hash*=1099511628211ULL; }
        hash^=0; hash*=1099511628211ULL;
    }
    return hash;
}


bool isNavigationApp(const char* id) {
    return phone::isGoogleMaps(id) || strcmp(id, "com.apple.Maps") == 0;
}

const char* appName(const char* id) {
    const char* resolved=hudSettingsAppName(id);
    if(resolved[0]) return resolved;
    if (phone::isGoogleMaps(id)) return "Google Maps";
    if (strcmp(id, "com.apple.Maps") == 0) return "Apple Maps";
    if (strcmp(id, "com.apple.MobileSMS") == 0) return "Tin nhắn";
    if (strcmp(id, "com.apple.mobilephone") == 0) return "Điện thoại";
    if (strstr(id, "zalo") || strstr(id, "Zalo")) return "Zalo";
    if (strstr(id, "Messenger")) return "Messenger";
    if (strstr(id, "WhatsApp")) return "WhatsApp";
    return id[0] ? id : "Thông báo iPhone";
}

void updateInboxCount() {
    if (refreshBusy) {
        lv_label_set_text(inboxCount, "Đang làm mới...");
    } else if (!feedbackUntil) {
        if (count) lv_label_set_text_fmt(inboxCount, "%u thông báo", unsigned(count));
        else lv_label_set_text(inboxCount, "0 thông báo");
    }
}

void receivedTime(const InboxEntry& entry, char* text, size_t capacity, bool withDate) {
    int64_t seconds = entry.receivedUnix;
    if (!seconds && clockValid) seconds = time(nullptr) - uint32_t(millis()-entry.receivedMillis)/1000;
    if (!seconds) { snprintf(text,capacity,"--:--"); return; }
    const time_t local=seconds+utcOffset; tm date{}; gmtime_r(&local,&date);
    if (withDate) snprintf(text,capacity,"%02d/%02d %02d:%02d",date.tm_mday,date.tm_mon+1,date.tm_hour,date.tm_min);
    else snprintf(text,capacity,"%02d:%02d",date.tm_hour,date.tm_min);
}

bool sourceTime(const InboxEntry& entry, char* text, size_t capacity, bool withDate) {
    const char* value=entry.date;
    if (!phone::notificationDateKey(value)) return false;
    if (withDate) snprintf(text,capacity,"%.2s/%.2s %.2s:%.2s",value+6,value+4,value+9,value+11);
    else snprintf(text,capacity,"%.2s:%.2s",value+9,value+11);
    return true;
}

void sortInbox() {
    auto key=[](const InboxEntry& entry,char* text) {
        char checked[32];
        if(sourceTime(entry,checked,sizeof(checked),true)) { memcpy(text,entry.date,16); return; }
        if(entry.receivedUnix) {
            const time_t local=entry.receivedUnix+utcOffset; tm date{}; gmtime_r(&local,&date);
            strftime(text,16,"%Y%m%dT%H%M%S",&date);
        } else text[0]=0;
    };
    std::stable_sort(notices,notices+count,[&](const InboxEntry& a,const InboxEntry& b) {
        char first[16]{},second[16]{}; key(a,first); key(b,second);
        if(first[0] && second[0]) { const int compare=strcmp(first,second); if(compare) return compare>0; }
        else if(bool(first[0])!=bool(second[0])) return first[0]!=0;
        return int32_t(a.receivedMillis-b.receivedMillis)>0;
    });
    if(count>10) count=10;
}

// iPhone text often carries emoji (🎁, ⚠️) that the bundled fonts lack and LVGL
// draws as a box. Keep only code points the label's font can render; optionally
// flatten line breaks for one-line rows. Spaces left by removed emoji collapse.
void setFontSafeText(lv_obj_t* target, const char* text, bool flatten) {
    const lv_font_t* font=lv_obj_get_style_text_font(target,LV_PART_MAIN);
    char out[1024]; size_t used=0;
    const auto* at=reinterpret_cast<const uint8_t*>(text ? text : "");
    while(*at && used+5<sizeof(out)) {
        uint32_t cp=*at; size_t n=1;
        if(cp>=0xF0 && at[1] && at[2] && at[3]) { cp=((cp&7)<<18)|((at[1]&63)<<12)|((at[2]&63)<<6)|(at[3]&63); n=4; }
        else if(cp>=0xE0 && at[1] && at[2]) { cp=((cp&15)<<12)|((at[1]&63)<<6)|(at[2]&63); n=3; }
        else if(cp>=0xC0 && at[1]) { cp=((cp&31)<<6)|(at[1]&63); n=2; }
        const uint8_t* bytes=at; at+=n;
        if(cp=='\r' || cp=='\t' || (flatten && cp=='\n')) cp=' ';
        if(cp==' ') { if(used && out[used-1]!=' ' && out[used-1]!='\n') out[used++]=' '; continue; }
        if(cp=='\n') { while(used && out[used-1]==' ') --used; out[used++]='\n'; continue; }
        lv_font_glyph_dsc_t glyph;
        if(cp<0x20 || !lv_font_get_glyph_dsc(font,&glyph,cp,0)) continue;
        if(n==1) out[used++]=char(cp); else { memcpy(out+used,bytes,n); used+=n; }
    }
    while(used && (out[used-1]==' ' || out[used-1]=='\n')) --used;
    out[used]=0;
    if(strcmp(lv_label_get_text(target),out)) lv_label_set_text(target,out);
}
void setInboxPreview(lv_obj_t* target, const char* text) { setFontSafeText(target,text,true); }

void refreshInbox() {
    if (!inboxList) return;
    sortInbox();
    bool found=false;
    for (size_t i=0;i<count;++i) if (notices[i].uid==detailUid) { selected=i; found=true; }
    if (detailOpen && !found) detailOpen=false;
    lv_obj_set_hidden(inboxDetail,!detailOpen);
    lv_obj_set_hidden(inboxList,detailOpen);
    for (size_t i=0;i<10;++i) {
        lv_obj_set_hidden(inboxRows[i], i>=count);
        if (i>=count) continue;
        const auto& entry=notices[i];
        const char* app=appName(entry.app);
        // Badge: first letter of the app name on a colour derived from the app id.
        static const uint32_t badgeColors[]={0x0A6CFF,0x9A3FD6,0x1E9E4A,0xC96A00,0xE0245E,0x0E8FA8};
        uint32_t hash=5381; for(const char* p=entry.app;*p;++p) hash=hash*33+uint8_t(*p);
        lv_obj_set_style_bg_color(rowBadges[i],lv_color_hex(badgeColors[hash%6]),0);
        char initial[5]={}; size_t n=1; if(uint8_t(app[0])>=0xC0) { n=2; while(n<4 && (uint8_t(app[n])&0xC0)==0x80) ++n; }
        memcpy(initial,app,std::min(n,strlen(app))); lv_label_set_text(rowBadgeText[i],initial);
        char stamp[32]; if (!sourceTime(entry,stamp,sizeof(stamp),false)) receivedTime(entry,stamp,sizeof(stamp),false);
        lv_label_set_text(rowTimes[i],stamp);
        setInboxPreview(rowTitles[i],entry.deleting ? "Đang xóa trên iPhone..." : entry.title[0] ? entry.title : app);
        char preview[200]; snprintf(preview,sizeof(preview),"%s · %s",app,entry.message[0] ? entry.message : "Không có nội dung xem trước");
        setInboxPreview(rowContents[i],preview);
    }
    inboxRowsChanged();
    if (detailOpen) {
        const auto& entry=notices[selected];
        const char* app=appName(entry.app);
        const char* title=entry.title[0] ? entry.title : app;
        setFontSafeText(inboxTitle,title,true);
        char when[32]; if(!sourceTime(entry,when,sizeof(when),true)) receivedTime(entry,when,sizeof(when),true);
        lv_label_set_text_fmt(inboxTime,"%s · %s",app,when);
        // A headline too long for the title row is repeated in full above the message.
        lv_point_t size{}; lv_text_get_size(&size,lv_label_get_text(inboxTitle),textFont,0,0,LV_COORD_MAX,LV_TEXT_FLAG_NONE);
        const char* message=entry.message[0] ? entry.message : "iPhone không chia sẻ nội dung xem trước.";
        static char body[sizeof(entry.title)+sizeof(entry.message)+64];
        if(size.x>184) snprintf(body,sizeof(body),"%s\n%s",title,message); else strlcpy(body,message,sizeof(body));
        fitText(inboxBody,body,272,143);
        if (entry.deleting) lv_obj_add_state(detailDelete,LV_STATE_DISABLED);
        else lv_obj_remove_state(detailDelete,LV_STATE_DISABLED);
    }
    updateInboxCount();
}


void status(uint32_t color) {
    lv_obj_set_style_bg_color(statusDot, lv_color_hex(color), 0);
}

void setRefreshBusy(bool busy) {
    refreshBusy = busy;
    if (busy) lv_obj_add_state(refreshButton, LV_STATE_DISABLED);
    else lv_obj_remove_state(refreshButton, LV_STATE_DISABLED);
    lv_label_set_text(refreshCaption, LV_SYMBOL_REFRESH);
    updateInboxCount();
}

void feedback(const char* text) {
    feedbackUntil = millis() + 3000;
    lv_label_set_text(inboxCount, text);
}

void onRefresh(lv_event_t*) {
    switch (phoneLinkRefreshNotifications()) {
    case PhoneRefreshResult::Queued:
    case PhoneRefreshResult::Busy:
        feedbackUntil = 0;
        setRefreshBusy(true);
        break;
    case PhoneRefreshResult::Disconnected:
        feedback("Chưa kết nối");
        break;
    case PhoneRefreshResult::Pairing:
        feedback("Chờ ghép đôi");
        break;
    }
}

void openNotice(lv_event_t* event) {
    const size_t index=reinterpret_cast<uintptr_t>(lv_event_get_user_data(event));
    if (index>=count) return;
    detailUid=notices[index].uid; detailOpen=true;
    lv_obj_scroll_to_y(lv_obj_get_parent(inboxBody),0,LV_ANIM_OFF);
    refreshInbox();
}

void backToList(lv_event_t*) { detailOpen=false; refreshInbox(); }

void removeLocal(size_t index) {
    const uint32_t uid=notices[index].uid;
    const auto fingerprint=noticeFingerprint(notices[index]);
    bool remembered=false;
    for(size_t i=0;i<hiddenFingerprintCount;++i) if(hiddenFingerprints[i]==fingerprint) remembered=true;
    if(fingerprint && !remembered) {
        if(hiddenFingerprintCount==64) { memmove(hiddenFingerprints,hiddenFingerprints+1,63*sizeof(uint64_t)); --hiddenFingerprintCount; }
        hiddenFingerprints[hiddenFingerprintCount++]=fingerprint;
    }
    if (hiddenCount==64) { memmove(hiddenUids,hiddenUids+1,63*sizeof(uint32_t)); --hiddenCount; }
    hiddenUids[hiddenCount++]=uid;
    if (hasGoogleGuide && googleGuide.uid==uid) hasGoogleGuide=false;
    if (popupUntil && popupUid==uid) { popupUntil=0; lv_obj_set_hidden(noticePopup,true); }
    for (size_t i=index+1;i<count;++i) notices[i-1]=notices[i];
    --count;
    if (hasNavigationNotice && lastNavigationUid==uid && !mapLive) clearMaps(false);
}

void requestDelete(size_t index) {
    auto& entry=notices[index];
    if (entry.deleting) return;
    if (entry.canDismiss) {
        if (phoneLinkDismiss(entry)) { entry.deleting=true; entry.deleteAt=millis(); }
        else feedback("Chưa gửi được lệnh xóa");
    } else { removeLocal(index); feedback("Đã ẩn trên HUD"); }
}

static uint32_t deleteAskedAt = 0;
void confirmDelete(lv_event_t*) {
    lv_obj_set_hidden(deleteDialog,true);
    // Only what was in the list when the question was asked.
    if (deletingAll) { for(size_t i=count;i>0;--i) if(int32_t(notices[i-1].receivedMillis-deleteAskedAt)<=0) requestDelete(i-1); }
    else for(size_t i=0;i<count;++i) if(notices[i].uid==deleteUid) { requestDelete(i); break; }
    refreshInbox();
}
void cancelDelete(lv_event_t*) { lv_obj_set_hidden(deleteDialog,true); }
void askDelete(lv_event_t* event) {
    deletingAll=lv_event_get_user_data(event)!=nullptr;
    if (!count) return;
    deleteUid=detailUid; deleteAskedAt=millis();
    bool supported=false;
    for(size_t i=0;i<count;++i) if(notices[i].uid==deleteUid) supported=notices[i].canDismiss;
    lv_label_set_text(deletePrompt,deletingAll ? "Xóa tất cả? Mục iPhone không hỗ trợ sẽ chỉ ẩn trên HUD." :
        supported ? "Xóa thông báo này trên iPhone?" : "iPhone không hỗ trợ xóa mục này. Chỉ ẩn trên HUD?");
    lv_obj_set_hidden(deleteDialog,false);
}

void hidePopup() {
    popupUntil = 0;
    lv_obj_set_hidden(noticePopup, true);
}

static lv_point_t popupPressed{};
void onPopupPressed(lv_event_t*) { if (auto input = lv_indev_active()) lv_indev_get_point(input, &popupPressed); }

void onPopup(lv_event_t*) {
    lv_point_t released = popupPressed;
    if (auto input = lv_indev_active()) lv_indev_get_point(input, &released);
    // A swipe over the card puts it away; only a tap opens the message.
    if (abs(released.x - popupPressed.x) > 24 || abs(released.y - popupPressed.y) > 24) { hidePopup(); return; }
    if (!popupUid) { hidePopup(); return; } // weather warning, not an inbox item
    detailUid=popupUid; detailOpen=true;
    refreshInbox();
    showPage(1);
}

void onPopupClose(lv_event_t*) { hidePopup(); }

// Badge colour from the app id and the first letter of its display name (same as the inbox rows).
void setPopupBadge(const char* appId, const char* name, uint32_t fixedColor) {
    static const uint32_t badgeColors[]={0x0A6CFF,0x9A3FD6,0x1E9E4A,0xC96A00,0xE0245E,0x0E8FA8};
    uint32_t hash=5381; for(const char* p=appId;*p;++p) hash=hash*33+uint8_t(*p);
    const uint32_t accent = fixedColor ? fixedColor : badgeColors[hash%6];
    lv_obj_set_style_bg_color(popupBadge, lv_color_hex(accent), 0);
    char initial[5]={}; size_t n=1; if(uint8_t(name[0])>=0xC0) { n=2; while(n<4 && (uint8_t(name[n])&0xC0)==0x80) ++n; }
    memcpy(initial,name,std::min(n,strlen(name)));
    lv_label_set_text(popupApp, initial);
}

constexpr int POPUP_MAP_W = 208;
void revealPopup(uint32_t ms) {
    // Card as tall as its text. Over a live map only a strip with two lines at the bottom:
    // the road comes first, a tap opens the whole message.
    lv_obj_set_hidden(popupAppName, mapFull);
    lv_obj_set_pos(popupBody, mapFull ? 50 : 8, mapFull ? 25 : 46);
    lv_obj_set_width(popupBody, mapFull ? POPUP_MAP_W : 292);
    lv_obj_update_layout(popupText);
    const int height = mapFull ? 38 : std::min(182, std::max(44, int(lv_obj_get_height(popupText))));
    const int total = height + (mapFull ? 31 : 54);
    lv_obj_set_height(popupBody, height);
    lv_obj_set_height(noticePopup, total);
    lv_obj_set_style_outline_width(noticePopup, mapFull ? 0 : 4, 0);
    lv_obj_set_y(noticePopup, mapFull ? 236 - total : (240 - total) / 2);
    if (lv_obj_is_hidden(noticePopup)) overlayShownAt = millis();
    popupUntil = millis() + ms;
    if (popupBody) lv_obj_scroll_to_y(popupBody, 0, LV_ANIM_OFF);
    lv_obj_set_hidden(noticePopup, false);
    lv_obj_move_foreground(noticePopup);
    lv_obj_fade_in(noticePopup, 180, 0);
}

void showNoticePopup(const phone::Notice& notice) {
    if (quietNotices) return;
    if (notice.preExisting || currentPage == 1 || lv_obj_is_visible(pairingPanel)) return;
    if (currentPage == 2 && isNavigationApp(notice.app)) return;
    popupUid = notice.uid;
    const char* app = appName(notice.app);
    setPopupBadge(notice.app, app);
    const char* sender = notice.title[0] ? notice.title : app;
    const char* sub = (notice.title[0] && strcmp(notice.title, app) != 0) ? app : "Thông báo mới";
    const char* body = notice.message[0] ? notice.message : "Thông báo mới";
    setFontSafeText(popupSender, sender, true);
    setFontSafeText(popupAppName, sub, true);
    const bool shortBody = strlen(body) <= 48 && !strchr(body, '\n');
    if (mapFull) {
        lv_obj_set_width(popupText, POPUP_MAP_W);
        lv_obj_set_style_text_line_space(popupText, -2, 0);
        lv_obj_set_style_text_font(popupText, &hud_font_vietnamese_14, 0);
        setFontSafeText(popupText, body, true);
    } else if (shortBody) {
        lv_obj_set_width(popupText, 288);
        lv_obj_set_style_text_font(popupText, &hud_font_vietnamese_24, 0);
        setFontSafeText(popupText, body, false);
    } else fitText(popupText, body, 288, 182);
    size_t letters = 0; for (const char* p = body; *p; ++p) letters += (uint8_t(*p) & 0xC0) != 0x80;
    // Long messages stay longer, except over the map where the road comes first.
    revealPopup(mapFull || letters < 60 ? 8000 : std::min<uint32_t>(20000, 8000 + 50 * (letters - 60)));
}

void hideCallBanner() {
    callBannerUntil = 0;
    callBannerUid = 0;
    if (callBanner) lv_obj_set_hidden(callBanner, true);
}

void onCallBanner(lv_event_t*) { hideCallBanner(); }

void showIncomingCallBanner(const phone::Notice& notice) {
    if (!callBanner || lv_obj_is_visible(pairingPanel)) return;
    hidePopup();
    callBannerUid = notice.uid;
    callBannerUntil = millis() + 20000;
    const char* app = appName(notice.app);
    setFontSafeText(callTitle, notice.title[0] ? notice.title : "Cuộc gọi đến", true);
    char sub[128];
    snprintf(sub, sizeof(sub), "Cuộc gọi đến · %s", app);
    setFontSafeText(callSub, sub, true);
    overlayShownAt = millis();
    lv_obj_set_y(callBanner, mapFull ? 184 : 6);        // keep the turn instructions visible
    lv_obj_set_hidden(callBanner, false);
    lv_obj_move_foreground(callBanner);
    wakeRequested = true;
    aiVoicePlayTone(4);
}

PhoneMusicCommand playCommand() {
    if (supportedMusicCommands & (1 << unsigned(PhoneMusicCommand::Toggle))) return PhoneMusicCommand::Toggle;
    return musicPlaying ? PhoneMusicCommand::Pause : PhoneMusicCommand::Play;
}

void updateMusicControls() {
    const PhoneMusicCommand commands[] = {PhoneMusicCommand::VolumeDown, PhoneMusicCommand::Previous,
        playCommand(), PhoneMusicCommand::Next, PhoneMusicCommand::VolumeUp};
    for (int i = 0; i < MUSIC_BUTTON_COUNT; ++i) {
        if (musicAvailable && (supportedMusicCommands & (1 << unsigned(commands[i]))))
            lv_obj_remove_state(musicButtons[i], LV_STATE_DISABLED);
        else lv_obj_add_state(musicButtons[i], LV_STATE_DISABLED);
    }
    lv_label_set_text(musicPlayIcon, musicPlaying ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
}

void musicHint(const char* text) {
    musicFeedbackUntil = millis() + 2500;
    lv_label_set_text(musicStatus, text);
}

void onMusicCommand(lv_event_t* event) {
    const intptr_t button = reinterpret_cast<intptr_t>(lv_event_get_user_data(event));
    const PhoneMusicCommand commands[] = {PhoneMusicCommand::VolumeDown, PhoneMusicCommand::Previous,
        playCommand(), PhoneMusicCommand::Next, PhoneMusicCommand::VolumeUp};
    if (button < 0 || button >= MUSIC_BUTTON_COUNT) return;
    const auto command = commands[button];
    musicHint(phoneLinkMusicCommand(command) ? "Đang gửi..." : "Chưa điều khiển được");
}

void resetMusic() {
    musicPlaybackKnown=false;
    musicAvailable = musicPlaying = false;
    supportedMusicCommands = 0;
    musicVolumePercent = -1;
    musicFeedbackUntil = 0;
    lv_label_set_text(musicTitle, "Mở nhạc trên iPhone");
    lv_label_set_text(musicArtist, "Tên bài và ca sĩ sẽ hiện ở đây");
    lv_label_set_text(musicStatus, "Chờ trình phát nhạc");
    lv_label_set_text(musicVolume, "--%");
    lv_bar_set_value(musicVolumeBar, 0, LV_ANIM_OFF);
    lv_label_set_text(musicPlayer, "Nhạc iPhone");
    updateMusicControls();
}

}  // namespace hud_ui
