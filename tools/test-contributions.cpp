// g++ -m32 -std=c++17 -Iap -Iap/vendor/json/include -Iexternals/SDL/include tools/test-contributions.cpp -lcrypto -pthread -o /tmp/test-contributions
// Run in a temporary directory. No real network, installation key or dialogs.
#include "../ap/ap_contribute.cpp"
#define main pack_tests
#include "test-lap-upload.cpp"
#undef main
static int choice, response;
static bool learn, sawDetails;
static Bytes sent;
bool AP_ContributionKey(std::string &key) { key.assign(64,'a'); return true; }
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
        if (b.buttonID == 2) assert(body.find("public credit as Racer") != std::string::npos);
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
    assert(!e.relic && key == channels[0].key && b[4] == channels[0].sending);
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
    apShareAI = apShareRelics = true;
    AP_ContributionInit();
    assert(!apShareAI && !apShareRelics);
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
    ai = Channel(false);
    AP_ContributionInit();
    assert(apShareAI && ai.credit=="Racer" && ai.pending.size()==3);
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
    fs::current_path(original);
    fs::remove(dir);
    std::cout<<"Queue, consent, retry, credit and integrity checks passed\n";
}
