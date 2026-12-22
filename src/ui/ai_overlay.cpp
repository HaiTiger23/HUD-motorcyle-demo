#include "../companion_ui_internal.h"
#include "transition.h"

namespace hud_ui {
void closeAi(lv_event_t*) { pendingAiGesture=hudvoice::Gesture::Close; }

static void applyAiPage(int page) { showPage(page); updateWallFace(millis()); }

void executeAiTool(const AiToolRequest& request) {
    static char output[3072]; output[0]=0;
    bool ok=false;
    if(request.action==1 && request.value<=3) {
        const size_t limit=std::min(size_t(request.value),count);
        size_t used=snprintf(output,sizeof(output),"HUD có %u thông báo%s",unsigned(count),limit ? "; các mục mới nhất:\n" : ".");
        for(size_t i=0;i<limit;++i) {
            char when[40],line[1024];
            if(!sourceTime(notices[i],when,sizeof(when),true)) receivedTime(notices[i],when,sizeof(when),true);
            snprintf(line,sizeof(line),"%u. %s (%s)\n%s\n%s\n",unsigned(i+1),appName(notices[i].app),when,
                notices[i].title,notices[i].message[0] ? notices[i].message : "iPhone chưa chia sẻ nội dung.");
            size_t n=std::min(strlen(line),sizeof(output)-used-1);
            if(n<strlen(line)) while(n && (uint8_t(line[n])&0xc0)==0x80) --n;
            memcpy(output+used,line,n); used+=n; output[used]=0;
        }
        ok=true;
    } else if(request.action==2 && request.value==0) {
        if(musicAvailable) {
            snprintf(output,sizeof(output),"%s\n%s\n%s. Âm lượng: %s",
                lv_label_get_text(musicTitle),lv_label_get_text(musicArtist),
                musicPlaybackKnown ? (musicPlaying ? "Đang phát" : "Đang dừng") : "Chưa rõ trạng thái phát",
                lv_label_get_text(musicVolume)); ok=true;
        } else strlcpy(output,"Chưa có dữ liệu trình phát nhạc từ iPhone.",sizeof(output));
    } else if(request.action==3 && request.value<=6) {
        auto command=PhoneMusicCommand(request.value);
        if(!musicAvailable) strlcpy(output,"Chưa kết nối điều khiển nhạc. Mở trình phát trên iPhone trước.",sizeof(output));
        else if(musicPlaybackKnown && ((request.value==0 && musicPlaying) || (request.value==1 && !musicPlaying))) {
            strlcpy(output,musicPlaying ? "Nhạc đang phát rồi." : "Nhạc đang dừng rồi.",sizeof(output)); ok=true;
        } else {
            if(request.value<=1 && !(supportedMusicCommands&(1<<request.value)) && musicPlaybackKnown &&
               (supportedMusicCommands&(1<<unsigned(PhoneMusicCommand::Toggle)))) command=PhoneMusicCommand::Toggle;
            const char* names[]={"phát nhạc","dừng nhạc","phát/dừng nhạc","bài tiếp theo","bài trước","tăng âm lượng","giảm âm lượng"};
            if(!(supportedMusicCommands&(1<<unsigned(command)))) strlcpy(output,"Trình phát chưa hỗ trợ lệnh này.",sizeof(output));
            else if(phoneLinkMusicCommand(command)) { snprintf(output,sizeof(output),"Đã gửi lệnh %s tới iPhone.",names[request.value]); ok=true; }
            else strlcpy(output,"Chưa gửi được lệnh nhạc. Hãy thử lại.",sizeof(output));
        }
    } else if(request.action>=4 && request.action<=6) {
        auto settings=hudSettingsGet(); bool valid=true;
        if(request.action==4) { valid=request.value<8; settings.theme=request.value; }
        if(request.action==5) { valid=request.value<10; settings.face=request.value; }
        if(request.action==6) settings.timeoutSeconds=request.value;
        ok=valid && hudSettingsApply(settings);
        strlcpy(output,ok ? "Đã lưu và áp dụng cài đặt lên HUD." : "Cài đặt không hợp lệ hoặc chưa lưu được.",sizeof(output));
    } else if(request.action==7 && request.value<4) {
        showPage(request.value); ok=true; strlcpy(output,"Đã mở màn hình bạn chọn trên HUD.",sizeof(output));
    } else strlcpy(output,"HUD không hỗ trợ lệnh này.",sizeof(output));
    aiVoiceReplyTool(request,ok,output);
}

// Large text when the whole answer fits on the screen that way. Decided from the full text
// so the size does not change while the answer is being typed out.
static void pickAnswerFont(size_t index) {
    lv_point_t size{};
    lv_text_get_size(&size,aiTurns[index].answer,textFont,0,-2,AI_ANSWER_W,LV_TEXT_FLAG_NONE);
    const lv_font_t* font=size.y+10<=AI_LIST_H ? textFont : &hud_font_vietnamese_14;
    if(lv_obj_get_style_text_font(aiBodies[index*2+1],LV_PART_MAIN)!=font) lv_obj_set_style_text_font(aiBodies[index*2+1],font,0);
}
// Shows the answer from its first line; an answer that fits is simply the last thing on screen.
void showAnswerStart() {
    lv_obj_update_layout(aiChatList);
    lv_obj_scroll_to_y(aiChatList,lv_obj_get_y(aiRows[aiTurnCount*2-1])+lv_obj_get_scroll_y(aiChatList),LV_ANIM_OFF);
}

void renderAiMessage(size_t index,bool assistant,bool waiting) {
    auto& turn=aiTurns[index];
    const int row=index*2+(assistant ? 1 : 0);
    char* text=assistant ? turn.answer : turn.question;
    const size_t shown=assistant ? turn.shownAnswerBytes : strlen(text);
    if(assistant) pickAnswerFont(index);
    const char saved=text[shown]; text[shown]=0;
    lv_label_set_text(aiBodies[row],text[0] ? text : (waiting ? (aiRecordingNow ? "Đang nghe..." : "Đang trả lời...") : "Không có câu trả lời"));
    text[shown]=saved;
    lv_obj_update_layout(aiBodies[row]);
    const int height=lv_obj_get_height(aiBodies[row])+10;
    lv_obj_set_height(aiBubbles[row],height); lv_obj_set_height(aiRows[row],height);
}

void refreshAiChat(const AiVoiceView& view) {
    if(!aiTurns || !view.question[0]) return;
    const bool newTurn=!aiTurnCount || aiTurns[aiTurnCount-1].session!=view.session;
    const bool follow=newTurn || lv_obj_get_scroll_bottom(aiChatList)<30;
    if(newTurn) {
        if(aiTurnCount) aiTurns[aiTurnCount-1].shownAnswerBytes=strlen(aiTurns[aiTurnCount-1].answer);
        if(aiTurnCount==AI_TURNS) { memmove(aiTurns,aiTurns+1,sizeof(AiTurn)*(AI_TURNS-1)); --aiTurnCount; }
        aiTurns[aiTurnCount]={}; aiTurns[aiTurnCount++].session=view.session;
    }
    auto& turn=aiTurns[aiTurnCount-1];
    strlcpy(turn.question,view.question,sizeof(turn.question));
    if(strncmp(turn.answer,view.answer,turn.shownAnswerBytes)!=0) turn.shownAnswerBytes=0;
    strlcpy(turn.answer,view.answer,sizeof(turn.answer));
    const size_t length=strlen(turn.answer);
    if(turn.shownAnswerBytes>length) turn.shownAnswerBytes=0;
    if(length && !turn.shownAnswerBytes) {
        turn.shownAnswerBytes=hudvoice::revealUtf8(turn.answer,length,0,1); aiTypingAt=millis();
    }
    lv_obj_set_hidden(aiEmpty,true);
    for(int i=0;i<AI_TURNS*2;++i) {
        const size_t index=i/2; const bool assistant=i%2;
        lv_obj_set_hidden(aiRows[i],index>=aiTurnCount);
        if(index>=aiTurnCount) continue;
        renderAiMessage(index,assistant,view.busy && index==aiTurnCount-1);
    }
    if(follow) showAnswerStart();
}

void updateAiTyping(uint32_t now,const AiVoiceView& view) {
    if(!aiTurns || !aiTurnCount) return;
    auto& turn=aiTurns[aiTurnCount-1];
    const size_t length=strlen(turn.answer);
    if(turn.shownAnswerBytes<length && now-aiTypingAt>=20) {
        const bool follow=lv_obj_get_scroll_bottom(aiChatList)<30;
        const size_t steps=std::min(size_t(6),size_t((now-aiTypingAt)/20));
        turn.shownAnswerBytes=currentPage==AI_PAGE && turn.session==view.session ?
            hudvoice::revealUtf8(turn.answer,length,turn.shownAnswerBytes,steps) : length;
        aiTypingAt=now;
        renderAiMessage(aiTurnCount-1,true,false);
        if(follow) showAnswerStart();
    }
    const bool typing=turn.shownAnswerBytes<length;
    if(typing!=aiTypingStatus) {
        aiTypingStatus=typing;
        lv_label_set_text(aiStatus,typing ? "AI đang trả lời..." : view.status);
    }
}

// A pill whose icon and text are centred by flex layout (no hand-placed offsets).

void applyPendingAiGesture() {
    const auto action=pendingAiGesture;
    pendingAiGesture=hudvoice::Gesture::None;
    if(action==hudvoice::Gesture::Open) { mapDragging=false; appsEdgeSwipe(); }
    else if(action==hudvoice::Gesture::Close) { if(appFromMenu()) appBack(); else transitionStart(Motion::PreviousPage,applyAiPage,aiReturnPage); }
    else if(action==hudvoice::Gesture::Begin) {
        aiHolding=aiVoiceStart();
        lv_obj_set_hidden(aiListening,!aiHolding);
        if(!aiHolding) lv_label_set_text(aiStatus,"Kiểm tra mic và HUD Connect");
    } else if(action==hudvoice::Gesture::Send || action==hudvoice::Gesture::Cancel) {
        if(aiHolding) {
            if(action==hudvoice::Gesture::Cancel) aiVoiceCancel(); else aiVoiceStop();
        }
        aiHolding=false; lv_obj_set_hidden(aiListening,true);
    }
}

}  // namespace hud_ui
