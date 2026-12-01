// g++ -std=c++17 -Wall -Wextra -Werror -I include -I ap/vendor/json/include
// tools/test-saphi-catalogue.cpp platform/native_saphi_catalogue.cpp -o /tmp/test-saphi-catalogue
#include <platform/native_saphi_catalogue.h>
#include <nlohmann/json.hpp>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
using json = nlohmann::json;
static int checks, failures;
#define CHECK(x) do { checks++; if (!(x)) { failures++; std::printf("FAIL %d: %s\n", __LINE__, #x); } } while(0)
static json fixture()
{
    json lev={{"id",11},{"type","lev"},{"version","1.0.0"},{"modes",{"arcade"}},
        {"file_size",4096},{"crc32_hash",4294967295u},{"download_url","/api/v3/tracks/7/downloads/11"},{"is_current",true}};
    json vrm=lev;vrm["id"]=12;vrm["type"]="vrm";vrm["download_url"]="/api/v3/tracks/7/downloads/12";
    return {{"data",json::array({{{"id",7},{"name","Fixture Track"},{"author","Creator"},{"type","race"},
        {"is_active",true},{"lap_count",3},{"downloads",{lev,vrm}}}})}};
}
static int parse(const json &j, CustomSaphiCatalogue **out)
{
    char error[256];auto bytes=j.dump();
    return CustomSaphi_ParseCatalogue(bytes.data(),bytes.size(),out,error,sizeof error);
}
int main(int argc,char **argv)
{
    CustomSaphiCatalogue *c=nullptr;
    if(argc==2)
    {
        std::ifstream in(argv[1]);std::string s((std::istreambuf_iterator<char>(in)),{});char error[256];
        if(!CustomSaphi_ParseCatalogue(s.data(),s.size(),&c,error,sizeof error)) { std::puts(error);return 1; }
        size_t current=0, unavailable=0;
        for(size_t i=0;i<CustomSaphi_Count(c);i++) {auto *r=CustomSaphi_Row(c,i);current+=r->current;unavailable+=!!r->disabledReason[0];}
        std::printf("Live catalogue: %zu revisions, %zu current, %zu unavailable pairs\n",CustomSaphi_Count(c),current,unavailable);
        CustomSaphi_Free(&c);return 0;
    }
    auto j=fixture();CHECK(parse(j,&c));CHECK(CustomSaphi_Count(c)==1);
    auto r=*CustomSaphi_Row(c,0);CHECK(r.trackID==7 && r.lev.id==11 && r.vrm.id==12);
    CHECK(r.lev.crc32==UINT32_MAX && r.sourceLaps==3 && r.current && !r.disabledReason[0]);
    CHECK(!CustomSaphi_Row(c,1));CHECK(!parse(j,&c));CHECK(CustomSaphi_Count(c)==1);CustomSaphi_Free(&c);
    {
        auto source = fixture();
        auto &track = source["data"][0];
        track["lap_count"] = 7;
        // A current pair with source hashes can carry the author's targets.
        // Arcade is deliberately absent. Include a hundredth requiring rounding.
        for (auto &file : track["downloads"])
        {
            file["modes"] = {"relic_race"};
            file["sha256_hash"] = std::string(64, file["type"] == "lev" ? 'a' : 'b');
        }
        track["target_times"] = {
            {{"kind", "relic_platinum"}, {"time", 3500}},
            {{"kind", "relic_sapphire"}, {"time", 6001}},
            {{"kind", "relic_gold"}, {"time", 4500}}
        };
        auto checkTargets = [&](bool expected) {
            CHECK(parse(source, &c));
            const auto &selected = *CustomSaphi_Row(c, 0);
            const int targets[] = {57610, 43200, 33600};
            const int absent[3] = {};
            CHECK(!std::memcmp(selected.relicTicks, expected ? targets : absent, sizeof targets));
            CustomSaphi_Free(&c);
        };
        checkTargets(true);
        track["downloads"][0]["is_current"] = false;
        checkTargets(false);
        track["downloads"][0]["is_current"] = true;
        track["downloads"][1].erase("sha256_hash");
        checkTargets(false);
        track["downloads"][1]["sha256_hash"] = std::string(64, 'b');
        track["lap_count"] = nullptr;
        checkTargets(false);
        track["lap_count"] = 7;
        track["target_times"].push_back(track["target_times"][0]);
        checkTargets(false);
        track["target_times"].erase(3);
        track["target_times"][0]["time"] = 7000;
        checkTargets(false);
    }
    j["data"][0]["downloads"][1]["modes"]={"time_trial"};
    CHECK(parse(j,&c));CHECK(CustomSaphi_Count(c)==2);
    CHECK(CustomSaphi_Row(c,0)->disabledReason[0] && CustomSaphi_Row(c,1)->disabledReason[0]);CustomSaphi_Free(&c);
    /* A mode tag this client does not know (Saphi added ring_rally) is left
       out of the bits and never fails the catalogue; it still keeps pairs apart. */
    j=fixture();for(int i=0;i<2;i++) j["data"][0]["downloads"][i]["modes"]={"arcade","ring_rally"};
    CHECK(parse(j,&c));CHECK(CustomSaphi_Count(c)==1);
    CHECK(CustomSaphi_Row(c,0)->modeTags==1 && !CustomSaphi_Row(c,0)->disabledReason[0] && CustomSaphi_Row(c,0)->current);CustomSaphi_Free(&c);
    j["data"][0]["downloads"][1]["modes"]={"arcade"};
    CHECK(parse(j,&c));CHECK(CustomSaphi_Count(c)==2);
    CHECK(CustomSaphi_Row(c,0)->disabledReason[0] && CustomSaphi_Row(c,1)->disabledReason[0]);CustomSaphi_Free(&c);
    j=fixture();for(int i=0;i<2;i++) j["data"][0]["downloads"][i]["modes"]={"time_trial","relic_race","ctr_challenge","arcade","ring_rally","crystal_challenge","battle"};
    CHECK(parse(j,&c));CHECK(CustomSaphi_Count(c)==1 && CustomSaphi_Row(c,0)->modeTags==63);CustomSaphi_Free(&c);
    j=fixture();j["data"][0]["downloads"][0]["modes"]={"ring_rally","ring_rally"};CHECK(!parse(j,&c));
    j=fixture();j["data"][0]["downloads"][0]["modes"]={"arcade","arcade"};CHECK(!parse(j,&c));
    j=fixture();j["data"][0]["downloads"].push_back(j["data"][0]["downloads"][0]);CHECK(!parse(j,&c));CHECK(!c);
    j=fixture();j["data"].push_back(j["data"][0]);CHECK(!parse(j,&c));
    for(const char *url:{"https://evil.test/api/v3/tracks/7/downloads/11","/api/v3/tracks/8/downloads/11", "//www.projectsaphi.com/x"})
    {j=fixture();j["data"][0]["downloads"][0]["download_url"]=url;CHECK(!parse(j,&c));}
    j=fixture();j["data"][0]["downloads"][0]["download_url"]="https://www.projectsaphi.com/api/v3/tracks/7/downloads/11";
    CHECK(parse(j,&c));CustomSaphi_Free(&c);
    j=fixture();j["data"][0]["downloads"][0]["file_size"]=9*1024*1024;CHECK(!parse(j,&c));
    j=fixture();j["data"][0]["downloads"][0]["crc32_hash"]=-1;CHECK(!parse(j,&c));
    j=fixture();j["data"][0]["downloads"][0]["file_size"]=0;j["data"][0]["downloads"][0]["download_url"]=nullptr;
    CHECK(parse(j,&c));CHECK(CustomSaphi_Row(c,0)->disabledReason[0]);CHECK(!CustomSaphi_Row(c,0)->lev.path[0]);CustomSaphi_Free(&c);
    j=fixture();j["data"][0]["name"]="Bad\nTitle";CHECK(!parse(j,&c));
    j=fixture();j["data"][0]["is_active"]=false;CHECK(parse(j,&c));CHECK(!CustomSaphi_Count(c));CustomSaphi_Free(&c);
    /* Track audio: one current .sca goes to the current revision only; none,
       two current, an old one, or a bad row leaves it off without failing. */
    auto withSca=[](std::initializer_list<json> scas){
        auto j=fixture();auto old=j["data"][0]["downloads"][0];old["id"]=9;old["version"]="0.9.0";old["is_current"]=false;
        old["download_url"]="/api/v3/tracks/7/downloads/9";j["data"][0]["downloads"].push_back(old);
        auto oldv=old;oldv["id"]=10;oldv["type"]="vrm";oldv["download_url"]="/api/v3/tracks/7/downloads/10";j["data"][0]["downloads"].push_back(oldv);
        for(const auto &s:scas) j["data"][0]["downloads"].push_back(s);
        return j;};
    json sca={{"id",13},{"type","sca"},{"version","1.0.0"},{"modes",json::array()},{"file_size",383176},{"crc32_hash",3314522919u},
        {"download_url","/api/v3/tracks/7/downloads/13"},{"is_current",true}};
    auto rowFor=[](CustomSaphiCatalogue *cat,const char *version){for(size_t i=0;i<CustomSaphi_Count(cat);i++) if(!std::strcmp(CustomSaphi_Row(cat,i)->version,version)) return CustomSaphi_Row(cat,i); return (const CustomSaphiRevision*)nullptr;};
    j=withSca({sca});CHECK(parse(j,&c));CHECK(CustomSaphi_Count(c)==2);
    CHECK(rowFor(c,"1.0.0")->sca.id==13 && rowFor(c,"1.0.0")->sca.bytes==383176 && rowFor(c,"1.0.0")->sca.crc32==3314522919u);
    CHECK(!std::strcmp(rowFor(c,"1.0.0")->sca.path,"/api/v3/tracks/7/downloads/13"));
    CHECK(rowFor(c,"0.9.0")->sca.id==0 && !rowFor(c,"0.9.0")->disabledReason[0]);CustomSaphi_Free(&c);
    j=withSca({});CHECK(parse(j,&c));CHECK(rowFor(c,"1.0.0")->sca.id==0);CustomSaphi_Free(&c);
    {auto second=sca;second["id"]=14;second["download_url"]="/api/v3/tracks/7/downloads/14";
     j=withSca({sca,second});CHECK(parse(j,&c));CHECK(rowFor(c,"1.0.0")->sca.id==0 && !rowFor(c,"1.0.0")->disabledReason[0]);CustomSaphi_Free(&c);
     second["is_current"]=false;j=withSca({sca,second});CHECK(parse(j,&c));CHECK(rowFor(c,"1.0.0")->sca.id==13);CustomSaphi_Free(&c);}
    {auto bad=sca;bad["download_url"]="https://evil.test/x";j=withSca({bad});CHECK(parse(j,&c));CHECK(rowFor(c,"1.0.0")->sca.id==0);CustomSaphi_Free(&c);}
    {auto big=sca;big["file_size"]=2*1024*1024;j=withSca({big});CHECK(parse(j,&c));CHECK(rowFor(c,"1.0.0")->sca.id==0);CustomSaphi_Free(&c);}
    {auto ref=sca;ref["download_url"]=nullptr;ref["file_size"]=0;j=withSca({ref});CHECK(parse(j,&c));CHECK(rowFor(c,"1.0.0")->sca.id==0);CustomSaphi_Free(&c);}
    {auto odd=sca;odd["is_current"]="yes";j=withSca({odd});CHECK(parse(j,&c));CHECK(rowFor(c,"1.0.0")->sca.id==0);CustomSaphi_Free(&c);}
    /* A4-74: author_id is read for the permission check; a missing or odd
       one leaves the author unknown and never fails the catalogue. A4-79:
       the adapter reads the track's `permissions` object (public_non_profit
       once specified); no object, or look-alike fields, stay unknown
       (auto_download is Saphi's own client hint, not permission). */
    j=fixture();CHECK(parse(j,&c));CHECK(CustomSaphi_Row(c,0)->authorID==0 &&
        CustomSaphi_Row(c,0)->saphiPermission==CUSTOM_SAPHI_PERMISSION_UNKNOWN);CustomSaphi_Free(&c);
    j=fixture();j["data"][0]["author_id"]=12;CHECK(parse(j,&c));CHECK(CustomSaphi_Row(c,0)->authorID==12);CustomSaphi_Free(&c);
    for(const json &odd:{json("12"),json(0),json(-3),json(1e12),json(nullptr),json(3.5)})
    {j=fixture();j["data"][0]["author_id"]=odd;CHECK(parse(j,&c));CHECK(CustomSaphi_Row(c,0)->authorID==0);CustomSaphi_Free(&c);}
    {
        j=fixture();auto &t=j["data"][0];
        t["author_id"]=1;t["permissions"]={{"client_download",true},{"listing","allow"}};
        t["allow_download"]=true;t["download_permission"]="granted";
        for(auto &m:t["downloads"]){m["auto_download"]=true;m["permission"]="allow";m["allow_third_party"]=true;}
        CHECK(parse(j,&c));CHECK(CustomSaphi_Row(c,0)->saphiPermission==CUSTOM_SAPHI_PERMISSION_UNKNOWN);CustomSaphi_Free(&c);
        t["permissions"]={{"client_download",false}};t["allow_download"]=false;
        CHECK(parse(j,&c));CHECK(CustomSaphi_Row(c,0)->saphiPermission==CUSTOM_SAPHI_PERMISSION_UNKNOWN);CustomSaphi_Free(&c);
    }
    /* A4-79: the track-level permissions object, for track and file rows
       alike (there is no per-file field). */
    {
        auto perm=[](bool specified,json pnp){return json{{"specified",specified},{"reach","public"},{"monetization","non_profit"},
            {"credit_required",true},{"saphi",true},{"public_non_profit",pnp}};};
        auto with=[&](json p,bool present=true){auto j=fixture();if(present) j["data"][0]["permissions"]=p;return j;};
        auto row=[&](const json &j,int *credit=nullptr){CustomSaphiCatalogue *cat=nullptr;int r=-1;
            if(parse(j,&cat)&&CustomSaphi_Count(cat)==1){r=CustomSaphi_Row(cat,0)->saphiPermission;if(credit)*credit=CustomSaphi_Row(cat,0)->creditRequired;}
            CustomSaphi_Free(&cat);return r;};
        int credit=-1;
        CHECK(row(with(perm(true,true)),&credit)==CUSTOM_SAPHI_PERMISSION_ALLOW && credit==CUSTOM_SAPHI_CREDIT_REQUIRED);
        CHECK(row(with(perm(true,false)))==CUSTOM_SAPHI_PERMISSION_DENY);
        CHECK(row(with(perm(false,true)),&credit)==CUSTOM_SAPHI_PERMISSION_UNKNOWN && credit==CUSTOM_SAPHI_CREDIT_UNKNOWN);
        CHECK(row(with(nullptr,false))==CUSTOM_SAPHI_PERMISSION_UNKNOWN);
        for(const json &odd:{json("allow"),json(nullptr),json(true),json(7),json::array(),json::object(),json{{"specified",true}},
            json{{"specified","true"},{"public_non_profit",true}},json{{"specified",true},{"public_non_profit","true"}},
            json{{"specified",true},{"public_non_profit",1}},json{{"specified",true},{"public_non_profit",nullptr}}})
            CHECK(row(with(odd))==CUSTOM_SAPHI_PERMISSION_UNKNOWN);
        /* The catalogue is never rejected for what is in permissions, and one bad track does not touch another. */
        {auto j=fixture();auto second=j["data"][0];second["id"]=8;second["permissions"]="junk";
         for(int i=0;i<2;i++){second["downloads"][i]["id"]=20+i;second["downloads"][i]["download_url"]="/api/v3/tracks/8/downloads/"+std::to_string(20+i);}
         j["data"][0]["permissions"]=perm(true,true);j["data"].push_back(second);
         CHECK(parse(j,&c));CHECK(CustomSaphi_Count(c)==2);
         for(size_t i=0;i<2;i++) CHECK(CustomSaphi_Row(c,i)->saphiPermission==(CustomSaphi_Row(c,i)->trackID==7?CUSTOM_SAPHI_PERMISSION_ALLOW:CUSTOM_SAPHI_PERMISSION_UNKNOWN));
         CustomSaphi_Free(&c);}
        /* reach, monetization and saphi do not decide. */
        {auto p=perm(true,true);p["reach"]="local";p["monetization"]="commercial";p["saphi"]=false;CHECK(row(with(p))==CUSTOM_SAPHI_PERMISSION_ALLOW);
         p=perm(true,false);p["reach"]="public";p["saphi"]=true;CHECK(row(with(p))==CUSTOM_SAPHI_PERMISSION_DENY);}
        /* File rows carry no field of their own: a per-file look-alike changes nothing. */
        {auto j=with(perm(true,true));for(auto &m:j["data"][0]["downloads"]) m["permissions"]=perm(true,false);CHECK(row(j)==CUSTOM_SAPHI_PERMISSION_ALLOW);}
    }
    std::printf("Saphi catalogue: %d checks, %d failures\n",checks,failures);return failures!=0;
}
