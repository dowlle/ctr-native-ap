// g++ -m32 -std=c++17 -Iap -Iap/vendor/json/include -Iexternals/SDL/include tools/test-contributions.cpp -lcrypto -pthread -o /tmp/test-contributions
// Run in a temporary directory. No real network, installation key or dialogs.
#include "../ap/ap_contribute.cpp"
#define main pack_tests
#include "test-lap-upload.cpp"
#undef main
static int choice, response;
static bool learn, sawDetails;
static std::string alias = "Racer";
static Bytes sent;
extern "C" int AP_LogicEvidence(int location, APLogicEvidence *out) {
    if (location < 35011000) return 0;
    *out = {"retail:0", "retail", 1, 1, location % 2, 2, 1, 1, 1, 1, 1, 0, 1, 1, 0, 8, -1};
    return 1;
}
static const std::string root(64, 'a'), oldRoot(64, 'b');
static bool legacyPresent, storageError;
extern "C" NativeLapUploadKeyStatus NativeLapUpload_Key(const char *, char out[65]) {
    if (storageError) return NATIVE_LAP_KEY_ERROR;
    std::memcpy(out, root.c_str(), 65);
    return NATIVE_LAP_KEY_READY;
}
extern "C" NativeLapUploadKeyStatus NativeLapUpload_LegacyKey(char out[65]) {
    if (!legacyPresent) return NATIVE_LAP_KEY_MISSING;
    std::memcpy(out, oldRoot.c_str(), 65);
    return NATIVE_LAP_KEY_READY;
}
extern "C" SDL_Window *SDL_GetKeyboardFocus() { return nullptr; }
extern "C" bool SDL_ShowMessageBox(const SDL_MessageBoxData *m, int *out) {
    const std::string body(m->message);
    assert(body.find("30 days") != std::string::npos);
    assert(body.find("installation key") == std::string::npos);
    assert(m->buttons[0].buttonID == 0);
    assert(m->buttons[0].flags & SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT);
    assert(m->buttons[0].flags & SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT);
    bool found = false;
    *out = learn ? 3 : choice;
    learn = false;
    for (int i=0; i<m->numbuttons; ++i) {
        const auto &b = m->buttons[i];
        assert(std::string(b.text).size() <= 10);
        if (b.buttonID == 2) assert(body.find("public credit as " + alias) != std::string::npos);
        if (b.buttonID == *out) found = true;
    }
    assert(found || *out == -1);
    return true;
}
extern "C" bool SDL_ShowSimpleMessageBox(SDL_MessageBoxFlags flags,const char*,const char* body,SDL_Window*) {
    assert(flags == SDL_MESSAGEBOX_INFORMATION && !sawDetails);
    assert(std::string(body).find("Turning sharing off") != std::string::npos);
    sawDetails = true;
    return true;
}
int ap_lap_upload::Post(const Endpoint &e, const std::string &key, const Bytes &b, std::chrono::milliseconds) {
    if (e.logic) assert(!e.relic && key == reports.key && key != channels[0].key);
    else assert(!e.relic && key == channels[0].key && b[4] == channels[0].sending);
    sent = b;
    return response;
}
static void sendTest(int code) {
    auto &ai = channels[0];
    ai.next = {};
    response = code;
    AP_ContributionTick(1);
    assert(ai.result);
    for (int i=0; i<1000 && ai.result->load()<0; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    AP_ContributionTick(1);
    assert(!ai.result);
}
int main(int argc, char **argv) {
    auto original = fs::current_path();
    char tmp[] = "/tmp/ctr-queue-XXXXXX";
    auto dir = mkdtemp(tmp);
    assert(dir);
    fs::current_path(dir);
    auto &ai = channels[0], &rel = channels[1];
    storageError = true;
    assert(ManualLapToken().empty());
    storageError = false;
    const auto manual = ManualLapToken();
    assert(manual.size() == 64 && manual == ManualLapToken());
    for (auto *c : {&ai, &rel}) c->identify();
    for (const auto &token : {manual, ai.key, rel.key}) {
        assert(token.size() == 64 && token != root && token != oldRoot);
        assert(token != ai.queueKey && token != rel.queueKey);
        assert(Mac(token, "local") != ai.queueKey && Mac(token, "local") != rel.queueKey);
    }
    assert(manual != ai.key && manual != rel.key && ai.key != rel.key && ai.queueKey != rel.queueKey);
    apShareAI = apShareRelics = true;
    AP_ContributionInit();
    assert(!apShareAI && !apShareRelics);
    for (bool relic : {false, true}) {
        choice = 0;
        AP_ContributionReview(relic);
        assert(!apShareAI && !apShareRelics);
        choice = 1;
        AP_ContributionReview(relic);
        assert(apShareAI == !relic && apShareRelics == relic);
        if (!relic) assert(ai.credit == "Anonymous");
        AP_ContributionInit();
        assert(apShareAI == !relic && apShareRelics == relic);
        bool *selected = relic ? &apShareRelics : &apShareAI;
        *selected = false;
        AP_ContributionChange(selected, "");
        assert(!apShareAI && !apShareRelics);
    }
    for (auto option : {&apShareAI, &apShareRelics}) {
        learn = true;
        sawDetails = false;
        choice = -1;
        *option = true;
        AP_ContributionChange(option,"Racer");
        assert(sawDetails && !*option && !ai.enabled && !rel.enabled);
    }
    for (choice=0; choice<=2; ++choice) {
        apShareAI = true;
        AP_ContributionChange(&apShareAI,choice==2 ? "Racer" : "");
        assert(apShareAI == (choice!=0));
        if (choice==1) {
            assert(ai.credit=="Anonymous");
            apShareAI=false;
            AP_ContributionChange(&apShareAI,"");
        }
    }
    auto rec = Recording(0,3);
    for (int i=0;i<2;++i) AP_ContributeLap(rec.data(),rec.size());
    assert(ai.pending.size()==3);
    // A name set after consent is reported, but the confirmed credit stays in
    // use, also after a restart, until the player confirms again.
    auto says = [](const char *name, APLapCredit credit, bool old) {
        const std::string status = AP_ContributionLapStatus(name);
        assert(AP_ContributionCredit(name) == credit);
        assert((status == "Turn off and on to change.") == old);
        assert(status.find("Racer") == std::string::npos && status.find("Lap Star") == std::string::npos);
    };
    says("Racer", AP_LAP_CREDIT_NAMED, false);
    says("", AP_LAP_CREDIT_NAMED, false); // no room and no nickname: nothing to compare
    says("Lap Star", AP_LAP_CREDIT_OLD, true);
    ai = Channel(false);
    AP_ContributionInit();
    assert(apShareAI && ai.credit == "Racer" && ai.pending.size() == 3);
    says("Lap Star", AP_LAP_CREDIT_OLD, true);
    apShareAI = true;
    AP_ContributionChange(&apShareAI, "Lap Star"); // no change asked for: no dialog, no new credit
    assert(ai.credit == "Racer" && ai.pending.size() == 3);
    const char *was = ai.status;
    ai.status = failure;
    assert(AP_ContributionLapStatus("Lap Star") == failure);
    ai.status = was;
    // Off clears laps under the old name. Declining leaves sharing off.
    apShareAI = false;
    AP_ContributionChange(&apShareAI, "Lap Star");
    assert(ai.pending.empty() && !fs::exists(ai.file()));
    says("Lap Star", AP_LAP_CREDIT_OFF, false);
    alias = "Lap Star";
    choice = 0;
    apShareAI = true;
    AP_ContributionChange(&apShareAI, "Lap Star");
    assert(!apShareAI && !ai.enabled);
    choice = 2;
    apShareAI = true;
    AP_ContributionChange(&apShareAI, "Lap Star");
    assert(apShareAI && ai.credit == "Lap Star");
    says("Lap Star", AP_LAP_CREDIT_NAMED, false);
    AP_ContributeLap(rec.data(), rec.size());
    const std::string renamed(ai.pending.front().begin(), ai.pending.front().end());
    assert(renamed.find("Lap Star") != std::string::npos && renamed.find("Racer") == std::string::npos);
    // Anonymous stays anonymous whatever name is set later.
    apShareAI = false;
    AP_ContributionChange(&apShareAI, "");
    choice = 1;
    apShareAI = true;
    AP_ContributionChange(&apShareAI, "Lap Star");
    says("Other", AP_LAP_CREDIT_ANONYMOUS, false);
    says("", AP_LAP_CREDIT_ANONYMOUS, false);
    apShareAI = false;
    AP_ContributionChange(&apShareAI, "");
    alias = "Racer";
    choice = 2;
    apShareAI = true;
    AP_ContributionChange(&apShareAI, "Racer");
    AP_ContributeLap(rec.data(), rec.size());
    assert(ai.credit == "Racer" && ai.pending.size() == 3);
    // Both old channels must migrate without changing credits, payloads or
    // order. Once migrated they no longer depend on the old installation key.
    const auto queued = ai.pending;
    auto legacyFile = [](const Channel &c, const std::string &credit, const std::deque<Bytes> &queue) {
        Json q = Json::array();
        for (const auto &row : queue) q.push_back(Json::binary(row));
        auto bytes = Json::to_cbor(Json::array({credit, q}));
        std::string data(bytes.begin(), bytes.end());
        std::ofstream(c.file(), std::ios::binary) << Mac(Mac(Mac(oldRoot, c.file()), "local"), data) << data;
    };
    legacyFile(ai, ai.credit, queued);
    legacyFile(rel, "", {});
    ai = Channel(false);
    AP_ContributionInit();
    assert(!apShareAI && !apShareRelics && ai.pending.empty());
    legacyPresent = true;
    AP_ContributionInit();
    assert(apShareAI && apShareRelics && ai.pending == queued && ai.credit == "Racer");
    legacyPresent = false;
    ai = Channel(false);
    rel = Channel(true);
    AP_ContributionInit();
    assert(apShareAI && apShareRelics && ai.credit=="Racer" && ai.pending == queued);
    apShareRelics=false;
    AP_ContributionChange(&apShareRelics,"");
    auto &b = ai.pending.front();
    std::string text(b.begin(),b.end());
    assert(text.find("Racer")!=std::string::npos && text.find("Test Driver")==std::string::npos);
    if (argc==2) std::ofstream(original/"auto.ctl1",std::ios::binary)<<text;
    AP_ContributionTick(0);
    assert(!ai.result);
    sendTest(503);
    assert(ai.pending.size()==3 && sent[4]==3);
    auto batch = sent;
    if (argc==2) std::ofstream(original/"batch.ctl1",std::ios::binary).write((char*)batch.data(),batch.size());
    sendTest(409);
    assert(sent==batch && ai.pending.size()==3);
    sendTest(409);
    assert(sent[4]==1 && ai.pending.size()==2);
    sendTest(201);
    sendTest(200);
    assert(ai.pending.empty());
    AP_ContributeLap(rec.data(),rec.size());
    sendTest(201);
    assert(sent==batch && ai.pending.empty());
    AP_ContributeLap(rec.data(),rec.size());
    auto other = Recording(3,1,2);
    AP_ContributeLap(other.data(),other.size());
    assert(ai.pending.size()==4);
    auto later = ai.pending.back();
    sendTest(429);
    assert(sent==batch && ai.pending.front()==later && ai.pending.size()==4);
    assert(ai.next > Clock::now()+std::chrono::minutes(59));
    AP_ContributionTick(1);
    assert(!ai.result);
    ai = Channel(false);
    ai.load();
    assert(ai.pending.front()==later && ai.pending.size()==4);
    sendTest(201);
    assert(sent==later && ai.pending.size()==3);
    sendTest(429);
    assert(sent==batch && ai.pending.size()==3);
    for (int i=0;i<3;++i) {
        sendTest(201);
        assert(sent[4]==1);
    }
    assert(ai.pending.empty());
    AP_ContributeLap(rec.data(),rec.size());
    choice=1;
    apShareRelics=true;
    AP_ContributionChange(&apShareRelics,"Racer");
    assert(rel.credit.empty() && rel.key!=ai.key);
    if (argc==2) {
        std::ifstream input(original/argv[1]);
        std::ofstream output(original/"auto.jsonl");
        std::string line;
        while (std::getline(input,line)) {
            AP_ContributeRelic(line.data(),line.size());
            assert(!rel.pending.empty());
            auto &r=rel.pending.back();
            output<<std::string(r.begin(),r.end())<<"\n";
        }
        assert(!rel.pending.empty());
    }
    apShareAI=false;
    AP_ContributionChange(&apShareAI,"");
    assert(!fs::exists(ai.file()) && ai.pending.empty() && rel.enabled);
    std::ofstream(rel.file(),std::ios::app)<<"tamper";
    rel=Channel(true);
    AP_ContributionInit();
    assert(!apShareAI && !apShareRelics && rel.pending.empty());
    fs::remove(rel.file());
    // A copied preference can't grant consent. A one-off report doesn't grant it either.
    apShareLogic = true;
    AP_ContributionInit();
    AP_LogicPickup(35011000);
    assert(!apShareLogic && pickups.empty() && !fs::exists(reports.file()));
    assert(!AP_LogicManual(1,1) && !AP_LogicManual(35011000,0));
    assert(AP_LogicManual(35011000,1));
    auto first = reports.installation, token = reports.key;
    AP_ContributionInit();
    assert(!apShareLogic && reports.pending.size()==1 && reports.installation==first);
    assert(reports.key==token && token!=manual && token!=ai.key && token!=rel.key);
    auto transmit = [](int code) {
        response=code;
        reports.next={};
        AP_ContributionTick(1);
        assert(reports.result);
        for (int i=0; i<1000 && reports.result->load()<0; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        AP_ContributionTick(1);
        assert(!reports.result);
        return Json::parse(sent);
    };
    auto once = transmit(503);
    assert(once["reports"][0]["reason"]==1 && once["installation"]==first);
    assert(transmit(200)==once && reports.pending.empty());
    choice=0;
    apShareLogic=true;
    AP_LogicChange();
    assert(!apShareLogic);
    choice=1;
    apShareLogic=true;
    AP_LogicChange();
    AP_ContributionInit();
    assert(apShareLogic && !apShareAI && !apShareRelics);
    for (int i : {0,0,1}) AP_LogicPickup(35011000+i);
    AP_ContributionTick(0);
    assert(pickups.size()==2 && reports.pending.empty());
    auto automatic=transmit(201);
    assert(automatic["reports"].size()==2 && automatic["reports"][0]["count"]==2);
    assert(automatic["reports"][1]["logic"]==1 && automatic["reports"][0]["logic"]==0);
    assert(automatic["reports"][0]["reason"]==0 && automatic["installation"]==first);
    assert(automatic["retry"]!=once["retry"] && automatic.size()==4);
    if (std::getenv("CTR_LOGIC_FIXTURE"))
        std::ofstream(original/"logic-fixture.jsonl")<<once.dump()<<"\n"<<automatic.dump()<<"\n";
    assert(AP_LogicManual(35011002,2));
    AP_LogicPickup(35011003);
    apResetLogic=true;
    AP_LogicChange();
    AP_ContributionInit();
    assert(apShareLogic && !apResetLogic && reports.key!=token && first!=reports.installation);
    assert(reports.pending.empty() && pickups.empty());
    AP_LogicPickup(35011000);
    assert(AP_LogicManual(35011001,3));
    apShareLogic=false;
    AP_LogicChange();
    assert(!apShareLogic && pickups.empty() && reports.pending.empty());
    std::ofstream(reports.file(),std::ios::app)<<"tamper";
    AP_ContributionInit();
    assert(!apShareLogic && !reports.enabled);
    fs::remove(reports.file());
    fs::current_path(original);
    fs::remove(dir);
    std::cout<<"Queue, consent, retry, credit and integrity checks passed\n";
}
