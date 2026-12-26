/* Authored arena content (#259). Anchors are stable pickup identities.
 * Mirrored from tools/fixtures/arcade-arenas-v1.json; no retail asset bytes. */
#ifndef AP_ARENA_CONTENT_H
#define AP_ARENA_CONTENT_H
static inline int AP_ArcadeArenaIndex(int level) {
 return level==20 ? 0 : level==22 ? 1 : level==24 ? 2 : -1;
}
static inline const char *AP_ArenaName(int level) {
 switch(level) {
 case 18:return "Nitro Court"; case 19:return "Rampage Ruins";
 case 20:return "Parking Lot"; case 21:return "Skull Rock";
 case 22:return "The North Bowl"; case 23:return "Rocky Road";
 case 24:return "Lab Basement"; default:return 0;
 }
}
static inline int AP_ArenaCompletionCode(int level) {
 int a=AP_ArcadeArenaIndex(level);
 if(a>=0)return 35028500+a;
 return level==21?35013000:level==19?35013001:level==23?35013002:level==18?35013003:0;
}
static inline int AP_ArenaPickupCode(int level,int ordinal) {
 int a=AP_ArcadeArenaIndex(level);
 if(ordinal<0 || ordinal>=20)return 0;
 if(a>=0)return 35028520+20*a+ordinal;
 a=level==21?0:level==19?1:level==23?2:level==18?3:-1;
 return a<0?0:35028400+20*a+ordinal;
}
static inline int AP_ArenaTimeLimit(int level) {
 return level==20?72000:level==22?86400:level==24?48000:level==21?79680:level==19?81600:level==23?76800:level==18?115200:0;
}
/* Parking Lot had 65 seconds before; its older rooms still carry that number.
 * They load, and play with the current limit. */
static inline int AP_ArenaTimeLimitKnown(int level,long long ticks) {
 return ticks>0 && (ticks==AP_ArenaTimeLimit(level) || (level==20 && ticks==62400));
}
static const short ap_arcade_anchors[3][20][3] = {
 { /* Parking Lot */
  {4700,384,4550},
  {2750,384,3200},
  {1240,0,4750},
  {1020,0,2550},
  {3620,0,850},
  {-4550,384,4700},
  {-3200,384,2750},
  {-4750,0,1240},
  {-2550,0,1020},
  {-850,0,3620},
  {-4700,384,-4550},
  {-2750,384,-3200},
  {-1240,0,-4750},
  {-1020,0,-2550},
  {-3620,0,-850},
  {4550,384,-4700},
  {3200,384,-2750},
  {4750,0,-1240},
  {2550,0,-1020},
  {850,0,-3620},
 },
 { /* The North Bowl */
  {840,0,770},
  {-1010,0,-760},
  {-2690,0,780},
  {-4360,0,2100},
  {-5246,228,4340},
  {-2572,208,5972},
  {530,-3,4750},
  {2880,0,3080},
  {4880,-2,2110},
  {6990,768,1730},
  {5630,768,5300},
  {2500,768,6758},
  {3070,279,290},
  {4720,49,-1990},
  {5404,768,-5234},
  {1650,12,-4430},
  {-848,-307,-3000},
  {-3090,-589,-4380},
  {-5800,768,-5000},
  {-6860,768,-1510},
 },
 { /* Lab Basement */
  {1040,0,1060},
  {2260,0,2310},
  {4528,0,1020},
  {4558,0,3150},
  {1490,0,4380},
  {-910,0,1080},
  {-2210,0,2320},
  {-1110,0,4542},
  {-3130,0,4548},
  {-4528,0,230},
  {-1150,0,-970},
  {-2250,0,-2230},
  {-4430,0,-1710},
  {-4558,0,-3400},
  {-1630,0,-4410},
  {1060,0,-980},
  {2230,0,-2220},
  {42,0,-4440},
  {2960,0,-4568},
  {4400,0,-2110},
 },
};
#endif
