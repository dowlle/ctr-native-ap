#ifdef CTR_CUSTOM_TRACKS
#include <platform/native_custom_content_verify.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>
#ifdef _WIN32
#include <windows.h>
#endif

#define LEV_MAX (16u*1024u*1024u)
#define VRM_MAX (4u*1024u*1024u)
#define INST_N 0x0c
#define INST_P 0x10
#define SPAWN_P 0x6c
#define CHECK_N 0x148
#define CHECK_P 0x14c
#define NAV_P 0x188
#define INST_SIZE 0x40
#define INST_MODEL_P 0x10
#define MODEL_ID 0x10
#define CHECK_SIZE 0x0c
#define NAV_HEAD 0x4c
#define NAV_FRAME 0x14
/* Quad blocks (#133 PR 4c): Level.ptr_mesh_info at 0, mesh_info numQuadBlock
   at 0 and ptrQuadBlockArray at 0xc; QuadBlock is 0x5c bytes, quadFlags at
   0x12, terrain_type at 0x38. A null mesh pointer counts as no quads (the
   synthetic harness LEVs have none; a retail or Saphi track always has one). A trigger quad (QUADBLOCK_FLAG_TRIGGER) ORs its
   terrain byte into the step flags (COLL.c), where bit 0x2 is
   COLL_STEP_TRIGGER_SUPER_TURBO_PAD (namespace_Coll.h). */
#define MESH_P 0x00
#define MESH_SIZE 0x20
#define MESH_QUAD_N 0x00
#define MESH_QUAD_P 0x0c
#define QUAD_SIZE 0x5c
#define QUAD_FLAGS 0x12
#define QUAD_TERRAIN 0x38
/* Texture pointers (ptr_texture_mid[4], ptr_texture_low). A nonzero one the
   pointer map does not relocate is never a pointer into the level. Coco Team
   Racing's track 5 (LEV 92d12259...) holds fixed PS1 addresses (0x80107d00 to
   0x8051xxxx) in every quad, filled at runtime by the pack's own code, and
   faults the first frame it draws. */
#define QUAD_TEX_MID 0x1c
#define QUAD_TEX_LOW 0x40
#define QUAD_FLAG_TRIGGER 0x0040u
#define STEP_SUPER_TURBO_PAD 0x02u
#define QUAD_MAX 65536u
#ifndef CTR_CCV_FAULT
#define CTR_CCV_FAULT(stage) 0
#endif

enum { PU_WUMPA=2, PU_TNT=6, PU_FRUIT=7, PU_RANDOM=8, PU_TIME1=9, PU_TIME2=10,
	PU_TIME3=11, START=0x15, FINISH=0x23, STATIC_TNT=0x27, STATIC_TIME1=0x5c,
	CRYSTAL=0x60, STATIC_TIME2=0x64, STATIC_TIME3=0x65, LETTER_C=0x93,
	LETTER_T=0x94, LETTER_R=0x95 };

struct LevView { const unsigned char *p; size_t n,map; const unsigned char *slots; size_t slotCount; };
static void seterr(char*d,size_t n,const char*s){if(d&&n)snprintf(d,n,"%s",s);}
static uint32_t rd32(const unsigned char*p){return(uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static int rd16s(const unsigned char*p){unsigned v=p[0]|((unsigned)p[1]<<8);return(v&0x8000)?(int)v-0x10000:(int)v;}
static int fits(size_t at,size_t n,size_t limit){return at<=limit&&n<=limit-at;}
static void digest(const unsigned char *p, size_t n, char out[NATIVE_SHA256_HEX_BYTES])
{
	unsigned char d[NATIVE_SHA256_DIGEST_BYTES];
	(void)NativeSha256_HexEquals;
	NativeSha256_Buffer(p, n, d);
	NativeSha256_ToHex(d, out);
}

static int read_file(const char*path,size_t max,unsigned char**out,size_t*n,char*e,size_t en)
{
#ifdef _WIN32
	HANDLE file;BY_HANDLE_FILE_INFORMATION info;wchar_t*wide;int length;DWORD got;unsigned char*p,extra;size_t size;
	if(!path||strlen(path)>32700){seterr(e,en,"file path is missing or too long");return 0;}
	length=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,NULL,0);
	if(!length){seterr(e,en,"file path is not UTF-8");return 0;}
	wide=malloc((size_t)length*sizeof(*wide));if(!wide){seterr(e,en,"allocation failed");return 0;}
	if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,wide,length)){free(wide);seterr(e,en,"file path conversion failed");return 0;}
	file=CreateFileW(wide,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,NULL);free(wide);
	if(file==INVALID_HANDLE_VALUE){seterr(e,en,"file could not be opened");return 0;}
	if(!GetFileInformationByHandle(file,&info)||GetFileType(file)!=FILE_TYPE_DISK||
	   (info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))||
	   info.nFileSizeHigh||!info.nFileSizeLow||(size_t)info.nFileSizeLow>max)
	{CloseHandle(file);seterr(e,en,"file is reparse-pointed, not regular, or outside size limit");return 0;}
	size=info.nFileSizeLow;p=malloc(size);if(!p){CloseHandle(file);seterr(e,en,"allocation failed");return 0;}
	if(!ReadFile(file,p,(DWORD)size,&got,NULL)||got!=size||!ReadFile(file,&extra,1,&got,NULL)||got)
	{free(p);CloseHandle(file);seterr(e,en,"file changed or short-read during acquisition");return 0;}
	CloseHandle(file);*out=p;*n=size;return 1;
#else
	struct stat a,b;FILE*f;unsigned char*p;size_t got;
	if(!path||lstat(path,&a)||!S_ISREG(a.st_mode)){seterr(e,en,"file is missing, symlinked, or not regular");return 0;}
	if(a.st_size<=0||(uint64_t)a.st_size>max){seterr(e,en,"file size is outside configured limit");return 0;}
	f=fopen(path,"rb");if(!f){seterr(e,en,"file could not be opened");return 0;}p=malloc((size_t)a.st_size);if(!p){fclose(f);seterr(e,en,"allocation failed");return 0;}
	got=fread(p,1,(size_t)a.st_size,f);if(got!=(size_t)a.st_size||fgetc(f)!=EOF||fstat(fileno(f),&b)||a.st_dev!=b.st_dev||a.st_ino!=b.st_ino||a.st_size!=b.st_size){free(p);fclose(f);seterr(e,en,"file changed or short-read during acquisition");return 0;}
	fclose(f);*out=p;*n=got;return 1;
#endif
}

int CustomContentVerify_Stamp(const char *path, struct CustomContentFileStamp *out)
{
	memset(out, 0, sizeof *out);
#ifdef _WIN32
	/* 100 ns units. */
	const uint64_t settle = 20000000u;
	wchar_t wide[1024];
	BY_HANDLE_FILE_INFORMATION info;
	FILE_BASIC_INFO basic;
	FILETIME clock;
	HANDLE file;
	int ok;
	uint64_t now;
	if (!path || !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, 1024)) return 0;
	file = CreateFileW(wide, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
	                   OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
	if (file == INVALID_HANDLE_VALUE) return 0;
	ok = GetFileType(file) == FILE_TYPE_DISK && GetFileInformationByHandle(file, &info) &&
	     !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
	     GetFileInformationByHandleEx(file, FileBasicInfo, &basic, sizeof basic) && basic.ChangeTime.QuadPart > 0;
	CloseHandle(file);
	if (!ok) return 0;
	GetSystemTimeAsFileTime(&clock);
	now = ((uint64_t)clock.dwHighDateTime << 32) | clock.dwLowDateTime;
	out->device = info.dwVolumeSerialNumber;
	out->file = ((uint64_t)info.nFileIndexHigh << 32) | info.nFileIndexLow;
	out->size = ((uint64_t)info.nFileSizeHigh << 32) | info.nFileSizeLow;
	out->modified = (uint64_t)basic.LastWriteTime.QuadPart;
	out->changed = (uint64_t)basic.ChangeTime.QuadPart;
#else
	/* Nanoseconds. */
	const uint64_t settle = 2000000000u;
	struct stat info;
	struct timespec clock;
	uint64_t now;
	if (!path || lstat(path, &info) || !S_ISREG(info.st_mode) || clock_gettime(CLOCK_REALTIME, &clock)) return 0;
	now = (uint64_t)clock.tv_sec * 1000000000u + (uint64_t)clock.tv_nsec;
	out->device = (uint64_t)info.st_dev;
	out->file = (uint64_t)info.st_ino;
	out->size = (uint64_t)info.st_size;
	out->modified = (uint64_t)info.st_mtim.tv_sec * 1000000000u + (uint64_t)info.st_mtim.tv_nsec;
	out->changed = (uint64_t)info.st_ctim.tv_sec * 1000000000u + (uint64_t)info.st_ctim.tv_nsec;
#endif
	out->settled = now > out->changed && now - out->changed > settle;
	return 1;
}

static int has_slot(const struct LevView*l,size_t wanted){size_t i;for(i=0;i<l->slotCount;i++)if((((size_t)rd32(l->slots+4*i)>>2)<<2)==wanted)return 1;return 0;}
static int lev_map(const unsigned char*f,size_t n,struct LevView*l,char*e,size_t en)
{
	size_t i,end;uint32_t nb;unsigned char*seen;if(n<8){seterr(e,en,"LEV too small");return 0;}memset(l,0,sizeof(*l));l->p=f+4;l->n=n-4;l->map=rd32(f);
	if((l->map&3)||l->map<0x190||!fits(l->map,4,l->n)){seterr(e,en,"invalid LEV pointer-map offset");return 0;}nb=rd32(l->p+l->map);
	if((nb&3)||nb/4>l->map/4){seterr(e,en,"invalid LEV pointer-map byte count");return 0;}end=l->map+4+(size_t)nb;
	if(end!=l->n){seterr(e,en,"truncated pointer map or trailing LEV bytes");return 0;}l->slots=l->p+l->map+4;l->slotCount=nb/4;
	seen=(unsigned char*)calloc((l->map+3)/4,1);if(!seen){seterr(e,en,"pointer-map validation allocation failed");return 0;}
	for(i=0;i<l->slotCount;i++){uint32_t raw=rd32(l->slots+4*i);size_t s=((size_t)raw>>2)<<2;uint32_t t;if(raw&3u){free(seen);seterr(e,en,"unaligned pointer-map slot");return 0;}if(!fits(s,4,l->map)){free(seen);seterr(e,en,"pointer-map slot outside retained payload");return 0;}if(seen[s/4]){free(seen);seterr(e,en,"duplicate pointer-map slot");return 0;}seen[s/4]=1;t=rd32(l->p+s);if((t&0xf0000000u)||t>=l->map){free(seen);if(e&&en)snprintf(e,en,"patched or out-of-range pointer target (slot 0x%lx)",(unsigned long)s);return 0;}}
	free(seen);
	return 1;
}
static int pointer(const struct LevView*l,size_t slot,size_t need,size_t*out,char*e,size_t en){uint32_t v;if(!fits(slot,4,l->map)){seterr(e,en,"required pointer slot outside LEV");return 0;}v=rd32(l->p+slot);if(!v){*out=0;return 1;}if(!has_slot(l,slot)||!fits(v,need,l->map)){seterr(e,en,"required pointer missing from map or out of range");return 0;}*out=v;return 1;}

struct RoadVertex { unsigned char position[6]; };

static int compare_road_vertices(const void *left, const void *right)
{
	const struct RoadVertex *a = left, *b = right;
	for (int lane = 0; lane < 6; lane += 2)
	{
		int difference = rd16s(a->position + lane) - rd16s(b->position + lane);
		if (difference) return difference;
	}
	return 0;
}

int CustomContentVerify_RoadHash(const unsigned char *lev, size_t bytes,
                                char out[NATIVE_SHA256_HEX_BYTES])
{
	static const char domain[] = "CTR road v1";
	struct LevView view;
	size_t mesh, quads, vertices, count = 0;
	unsigned char seen[65536 / 8] = {0};
	struct NativeSha256Ctx hash;
	unsigned char result[NATIVE_SHA256_DIGEST_BYTES];
	if (!out) return 0;
	out[0] = 0;
	if (!lev || bytes > LEV_MAX || !lev_map(lev, bytes, &view, NULL, 0) ||
	    !pointer(&view, MESH_P, MESH_SIZE, &mesh, NULL, 0) || !mesh) return 0;
	uint32_t quad_count = rd32(view.p + mesh + MESH_QUAD_N);
	uint32_t vertex_count = rd32(view.p + mesh + 4);
	if (!quad_count || quad_count > QUAD_MAX || !vertex_count || vertex_count > view.map / 16 ||
	    !pointer(&view, mesh + MESH_QUAD_P, quad_count * QUAD_SIZE, &quads, NULL, 0) || !quads ||
	    !pointer(&view, mesh + 0x10, vertex_count * 16, &vertices, NULL, 0) || !vertices) return 0;
	size_t capacity = vertex_count < 65536 ? vertex_count : 65536;
	struct RoadVertex *road = malloc(capacity * sizeof(*road));
	if (!road) return 0;
	for (uint32_t q = 0; q < quad_count; ++q)
	{
		const unsigned char *quad = view.p + quads + q * QUAD_SIZE;
		if (!(quad[QUAD_FLAGS + 1] & 0x10)) continue;
		for (int lane = 0; lane < 18; lane += 2)
		{
			unsigned index = quad[lane] | ((unsigned)quad[lane + 1] << 8);
			if (index >= vertex_count) { free(road); return 0; }
			unsigned mask = 1u << (index % 8);
			if (seen[index / 8] & mask) continue;
			seen[index / 8] |= mask;
			memcpy(road[count++].position, view.p + vertices + index * 16, 6);
		}
	}
	if (!count) { free(road); return 0; }
	qsort(road, count, sizeof(*road), compare_road_vertices);
	NativeSha256_Init(&hash);
	NativeSha256_Update(&hash, domain, sizeof domain);
	for (size_t i = 0; i < count; ++i)
		if (!i || compare_road_vertices(&road[i - 1], &road[i]))
			NativeSha256_Update(&hash, road[i].position, sizeof road[i].position);
	NativeSha256_Final(&hash, result);
	NativeSha256_ToHex(result, out);
	free(road);
	return 1;
}

static int nav_pointer(const struct LevView *l, size_t slot, size_t need, size_t *out, char *e, size_t en)
{
	if (!pointer(l, slot, need, out, e, en))
		return 0;
	// A null navigation pointer must be omitted from the relocation map.
	if (!*out && has_slot(l, slot))
	{
		seterr(e, en, "null navigation pointer in relocation map");
		return 0;
	}
	return 1;
}

/* A4-39: every nonzero quad texture pointer (QUAD_TEX_MID[4], QUAD_TEX_LOW)
   must be a slot the map relocates; the whole-map check already keeps every
   mapped target inside the payload. One pass over the map marks the texture
   fields it covers, so the cost is linear. */
static int quad_textures_mapped(const struct LevView*l,size_t quads,uint32_t nq,char*e,size_t en)
{
	static const unsigned char tex[5]={QUAD_TEX_MID,QUAD_TEX_MID+4,QUAD_TEX_MID+8,QUAD_TEX_MID+12,QUAD_TEX_LOW};
	unsigned char*marks=(unsigned char*)calloc((size_t)nq*5u,1);size_t i,k;
	if(!marks){seterr(e,en,"out of memory");return 0;}
	for(i=0;i<l->slotCount;i++){size_t s=((size_t)rd32(l->slots+4*i)>>2)<<2,at,q;if(s<quads)continue;at=s-quads;q=at/QUAD_SIZE;if(q>=nq)continue;for(k=0;k<5;k++)if(at%QUAD_SIZE==tex[k])marks[q*5+k]=1;}
	for(i=0;i<nq;i++)for(k=0;k<5;k++)if(rd32(l->p+quads+i*QUAD_SIZE+tex[k])&&!marks[i*5+k]){free(marks);seterr(e,en,"quad texture address outside the LEV");return 0;}
	free(marks);return 1;
}
static int vrm_image(const unsigned char*p,size_t n,char*e,size_t en){unsigned x,y,w,h;size_t px;if(n<20){seterr(e,en,"VRM header truncated");return 0;}x=p[12]|p[13]<<8;y=p[14]|p[15]<<8;w=p[16]|p[17]<<8;h=p[18]|p[19]<<8;if(!w||!h||x+w>1024||y+h>512||(size_t)w>SIZE_MAX/(size_t)h/2){seterr(e,en,"VRM rectangle invalid");return 0;}px=(size_t)w*h*2;if(n!=20+px){seterr(e,en,"VRM pixel size invalid");return 0;}return 1;}
/* A4-8 M04: the shortest distance from a checkpoint on the forward loop
   walked from node 0 (`onLoop`) that links forward to node 0, to node 0
   itself; ULONG_MAX when no such node exists. An orphan node near the start
   cannot hide a far finish. */
static unsigned long finish_gap(const unsigned char*cp,uint32_t count,const unsigned char*onLoop){unsigned long best=(unsigned long)-1;uint32_t i;for(i=0;i<count;i++){long long dx,dy,dz;unsigned long long d2,r=0,bit=1ull<<62;if(cp[i*12+8]!=0||!onLoop[i])continue;dx=rd16s(cp+i*12)-rd16s(cp);dy=rd16s(cp+i*12+2)-rd16s(cp+2);dz=rd16s(cp+i*12+4)-rd16s(cp+4);d2=(unsigned long long)(dx*dx+dy*dy+dz*dz);while(bit>d2)bit>>=2;while(bit){if(d2>=r+bit){d2-=r+bit;r=(r>>1)+bit;}else r>>=1;bit>>=2;}if(r<best)best=(unsigned long)r;}return best;}
static int vrm_valid(const unsigned char*p,size_t n,char*e,size_t en){size_t at;if(n<4){seterr(e,en,"VRM too small");return 0;}if(rd32(p)!=0x20)return vrm_image(p,n,e,en);at=4;for(;;){size_t z;if(!fits(at,4,n)){seterr(e,en,"packed VRM missing terminator");return 0;}z=rd32(p+at);at+=4;if(!z)return at==n?1:(seterr(e,en,"packed VRM trailing bytes"),0);if(z<20||!fits(at,z,n)||!vrm_image(p+at,z,e,en))return 0;at+=z;}}

static void evidence(struct CustomContentVerification*o,int m,int value,const char*why){o->fileAnalysis[m].result=value;snprintf(o->fileAnalysis[m].reason,sizeof o->fileAnalysis[m].reason,"%s",why);}
static void derive(struct CustomContentVerification*o){struct CustomContentMeasurements*m=&o->measured;evidence(o,0,m->checkpoints?CTR_CCV_DETECTED:CTR_CCV_NOT_DETECTED,m->checkpoints?"recognized checkpoint graph detected":"recognized checkpoint graph not detected");evidence(o,1,m->checkpoints&&m->relicCrates?CTR_CCV_DETECTED:CTR_CCV_NOT_DETECTED,m->checkpoints&&m->relicCrates?"recognized checkpoint graph and relic crates detected":"recognized relic-race structure not detected");evidence(o,2,m->checkpoints&&m->letterC&&m->letterT&&m->letterR?CTR_CCV_DETECTED:CTR_CCV_NOT_DETECTED,m->checkpoints&&m->letterC&&m->letterT&&m->letterR?"recognized checkpoint graph and C/T/R instances detected":"recognized CTR structure not detected");evidence(o,3,m->checkpoints&&m->spawns>=8&&m->navPaths?CTR_CCV_DETECTED:CTR_CCV_NOT_DETECTED,m->checkpoints&&m->spawns>=8&&m->navPaths?"recognized checkpoint, spawn, and navigation structures detected":"recognized arcade structure not detected");evidence(o,4,m->spawns&&m->crystals?CTR_CCV_DETECTED:CTR_CCV_NOT_DETECTED,m->spawns&&m->crystals?"recognized spawn and crystals detected":"recognized crystal structure not detected");}

static int analyze(const unsigned char*f,size_t n,struct CustomContentVerification*o,char*e,size_t en)
{
	struct LevView l;size_t inst=0,cp=0,nav=0,i;uint32_t count;if(!lev_map(f,n,&l,e,en))return 0;
	count=rd32(l.p+INST_N);if(count>65536||!pointer(&l,INST_P,(size_t)count*INST_SIZE,&inst,e,en)||(count&&!inst)){seterr(e,en,"invalid instance table");return 0;}o->measured.instances=count;
	for(i=0;i<count;i++){size_t model=0;uint32_t m;if(!pointer(&l,inst+i*INST_SIZE+INST_MODEL_P,MODEL_ID+2,&model,e,en)||!model){seterr(e,en,"invalid instance model pointer");return 0;}m=(uint32_t)l.p[model+MODEL_ID]|((uint32_t)l.p[model+MODEL_ID+1]<<8);switch(m){case PU_WUMPA:o->measured.looseWumpa++;break;case PU_FRUIT:o->measured.fruitCrates++;o->measured.ordinaryCrates++;break;case PU_RANDOM:o->measured.weaponCrates++;o->measured.ordinaryCrates++;break;case PU_TNT:case STATIC_TNT:o->measured.ordinaryCrates++;break;case PU_TIME1:case PU_TIME2:case PU_TIME3:case STATIC_TIME1:case STATIC_TIME2:case STATIC_TIME3:o->measured.relicCrates++;break;case LETTER_C:o->measured.letterC++;break;case LETTER_T:o->measured.letterT++;break;case LETTER_R:o->measured.letterR++;break;case CRYSTAL:o->measured.crystals++;break;case START:o->measured.startLines++;break;case FINISH:o->measured.finishLines++;break;}}
	count=rd32(l.p+CHECK_N);if(count){unsigned char seen[255]={0};size_t cur=0,steps=0;if(count>255||!pointer(&l,CHECK_P,(size_t)count*CHECK_SIZE,&cp,e,en)||!cp){seterr(e,en,"invalid checkpoint table");return 0;}for(i=0;i<count;i++){size_t k;for(k=8;k<12;k++){unsigned v=l.p[cp+i*12+k];if(v!=0xff&&v>=count){seterr(e,en,"checkpoint index out of range");return 0;}}}while(!seen[cur]&&steps<count){seen[cur]=1;cur=l.p[cp+cur*12+8];steps++;if(cur==0xff||cur>=count){seterr(e,en,"checkpoint chain does not cycle");return 0;}}o->measured.checkpoints=count;o->measured.finishGap=finish_gap(l.p+cp,count,seen);}
	for(i=0;i<8;i++){size_t j;int nz=0;for(j=0;j<12;j++)nz|=l.p[SPAWN_P+i*12+j];if(nz)o->measured.spawns++;}
	if(!nav_pointer(&l,NAV_P,12,&nav,e,en))return 0;
	if (nav)
	{
		for (i = 0; i < 3; i++)
		{
			size_t h = 0;
			int points;
			if (!nav_pointer(&l, nav + i * 4, NAV_HEAD, &h, e, en))
				return 0;
			if (!h || rd16s(l.p + h) != -0x1303)
				continue;
			points = rd16s(l.p + h + 2);
			if (points <= 0)
			{
				seterr(e, en, "navigation frame count invalid");
				return 0;
			}
			if (!fits(h, NAV_HEAD + ((size_t)points + 1) * NAV_FRAME, l.map))
			{
				seterr(e, en, "navigation frame range invalid");
				return 0;
			}
			o->measured.navPaths++;
		}
	}
	{size_t mesh=0,quads=0;uint32_t nq;if(!pointer(&l,MESH_P,MESH_SIZE,&mesh,e,en)){seterr(e,en,"invalid mesh info pointer");return 0;}nq=mesh?rd32(l.p+mesh+MESH_QUAD_N):0;if(mesh&&(nq>QUAD_MAX||!pointer(&l,mesh+MESH_QUAD_P,(size_t)nq*QUAD_SIZE,&quads,e,en)||(nq&&!quads))){seterr(e,en,"invalid quad block table");return 0;}o->measured.quadBlocks=nq;if(nq&&!quad_textures_mapped(&l,quads,nq,e,en))return 0;for(i=0;i<nq;i++){const unsigned char*q=l.p+quads+i*QUAD_SIZE;unsigned flags=q[QUAD_FLAGS]|((unsigned)q[QUAD_FLAGS+1]<<8);if((flags&QUAD_FLAG_TRIGGER)&&(q[QUAD_TERRAIN]&STEP_SUPER_TURBO_PAD))o->measured.superTurboPads++;}}
	derive(o);o->loadable=1;return 1;
}

static void reset_report(struct CustomContentOwnedPair*p){char a[NATIVE_SHA256_HEX_BYTES],b[NATIVE_SHA256_HEX_BYTES];snprintf(a,sizeof a,"%s",p->report.levSha256);snprintf(b,sizeof b,"%s",p->report.vrmSha256);memset(&p->report,0,sizeof p->report);snprintf(p->report.levSha256,sizeof p->report.levSha256,"%s",a);snprintf(p->report.vrmSha256,sizeof p->report.vrmSha256,"%s",b);p->report.levBytes=p->levBytes;p->report.vrmBytes=p->vrmBytes;}
static void analysis_error(struct CustomContentVerification*o,const char*why){int i;for(i=0;i<CTR_CCV_MODE_COUNT;i++)evidence(o,i,CTR_CCV_ERROR,why);}
int CustomContentVerify_AcquirePair(const char*a,const char*b,struct CustomContentOwnedPair*p,char*e,size_t en){if(!p){seterr(e,en,"output pair required");return 0;}memset(p,0,sizeof(*p));if(!read_file(a,LEV_MAX,&p->lev,&p->levBytes,e,en)||CTR_CCV_FAULT(CTR_CCV_FAULT_AFTER_LEV_COPY)){seterr(e,en,"LEV acquisition fault");CustomContentVerify_FreePair(p);return 0;}if(!read_file(b,VRM_MAX,&p->vrm,&p->vrmBytes,e,en)||CTR_CCV_FAULT(CTR_CCV_FAULT_AFTER_VRM_COPY)){seterr(e,en,"VRM acquisition fault");CustomContentVerify_FreePair(p);return 0;}digest(p->lev,p->levBytes,p->report.levSha256);digest(p->vrm,p->vrmBytes,p->report.vrmSha256);if(CTR_CCV_FAULT(CTR_CCV_FAULT_AFTER_HASHING)){seterr(e,en,"hashing fault");CustomContentVerify_FreePair(p);return 0;}p->report.levBytes=p->levBytes;p->report.vrmBytes=p->vrmBytes;seterr(e,en,"");return 1;}
int CustomContentVerify_AnalyzePair(struct CustomContentOwnedPair*p,char*e,size_t en){if(!p||!p->lev||!p->vrm){seterr(e,en,"acquired pair required");return 0;}reset_report(p);if(!analyze(p->lev,p->levBytes,&p->report,e,en)){analysis_error(&p->report,e&&e[0]?e:"LEV analysis failed");p->report.loadable=0;return 0;}p->report.loadable=0;seterr(e,en,"");return 1;}
int CustomContentVerify_ValidateLoadablePair(struct CustomContentOwnedPair*p,char*e,size_t en){if(!CustomContentVerify_AnalyzePair(p,e,en))return 0;if(!vrm_valid(p->vrm,p->vrmBytes,e,en)){p->report.loadable=0;return 0;}p->report.loadable=1;seterr(e,en,"");return 1;}
int CustomContentVerify_ReadPair(const char*a,const char*b,struct CustomContentOwnedPair*p,char*e,size_t en){if(!CustomContentVerify_AcquirePair(a,b,p,e,en))return 0;if(!CustomContentVerify_ValidateLoadablePair(p,e,en)){CustomContentVerify_FreePair(p);return 0;}return 1;}
void CustomContentVerify_FreePair(struct CustomContentOwnedPair*p){if(!p)return;free(p->lev);free(p->vrm);memset(p,0,sizeof(*p));}
/* INST_POS 0x30 (three s16) and INST_ROT 0x36 (three s16) in the 0x40-byte instance record. */
long CustomContentVerify_WeaponCrates(const struct CustomContentOwnedPair*pair,short(*out)[4],long max)
{
	struct LevView l;size_t inst=0,i;uint32_t count;long found=0;
	if(!pair||!pair->lev||!lev_map(pair->lev,pair->levBytes,&l,NULL,0))return -1;
	count=rd32(l.p+INST_N);
	if(count>65536||!pointer(&l,INST_P,(size_t)count*INST_SIZE,&inst,NULL,0)||(count&&!inst))return -1;
	for(i=0;i<count;i++)
	{
		size_t model=0;
		if(!pointer(&l,inst+i*INST_SIZE+INST_MODEL_P,MODEL_ID+2,&model,NULL,0)||!model)return -1;
		if((uint32_t)(l.p[model+MODEL_ID]|((uint32_t)l.p[model+MODEL_ID+1]<<8))!=PU_RANDOM)continue;
		if(out&&found<max)
		{
			const unsigned char*r=l.p+inst+i*INST_SIZE;
			out[found][0]=(short)rd16s(r+0x30);out[found][1]=(short)rd16s(r+0x32);
			out[found][2]=(short)rd16s(r+0x34);out[found][3]=(short)rd16s(r+0x38);
		}
		found++;
	}
	return found;
}
int CustomContentVerify_Files(const char*a,const char*b,struct CustomContentVerification*o,char*e,size_t en){struct CustomContentOwnedPair p;if(!o){seterr(e,en,"output required");return 0;}if(!CustomContentVerify_ReadPair(a,b,&p,e,en)){memset(o,0,sizeof(*o));return 0;}*o=p.report;CustomContentVerify_FreePair(&p);return 1;}
/* Most basic missing structure first; every text fits two 13-character menu
   lines, and the two usual ones fit one. Time Trial content often has a lap
   graph but no AI paths; its kart starts at the origin (all eight start slots
   zero, measured as none). */
int CustomContentVerify_ArcadeRaceReason(const struct CustomContentVerification*r,char*why,size_t n)
{
	const struct CustomContentMeasurements*m;
	char text[CTR_CCV_ARCADE_REASON_MAX];
	int ok=0;
	if(!r||!r->loadable||r->fileAnalysis[CTR_CCV_ARCADE].result==CTR_CCV_ERROR)snprintf(text,sizeof text,"Files failed checks");
	else if(m=&r->measured,r->fileAnalysis[CTR_CCV_ARCADE].result==CTR_CCV_DETECTED&&m->spawns>=8){text[0]=0;ok=1;}
	else if(!m->checkpoints)snprintf(text,sizeof text,"No lap checkpoints");
	else if(!m->navPaths)snprintf(text,sizeof text,"No AI paths");
	else if(m->spawns<8)snprintf(text,sizeof text,"Grid: %lu of 8",m->spawns);
	else snprintf(text,sizeof text,"No Arcade structures");
	seterr(why,n,text);
	return ok;
}
int CustomContentVerify_TimeTrialReason(const struct CustomContentVerification*r,char*why,size_t n)
{
	const char*text="";
	if(!r||!r->loadable||r->fileAnalysis[CTR_CCV_TIME_TRIAL].result==CTR_CCV_ERROR)text="Files failed checks";
	else if(r->fileAnalysis[CTR_CCV_TIME_TRIAL].result!=CTR_CCV_DETECTED)text="No lap checkpoints";
	seterr(why,n,text);
	return !text[0];
}
const char*CustomContentVerify_ModeSlug(int m){static const char*s[]={"time_trial","relic_race","ctr_challenge","arcade","crystal_challenge"};return m>=0&&m<5?s[m]:"unknown";}
const char*CustomContentVerify_EvidenceText(int r){if(r==CTR_CCV_DETECTED)return"Detected";if(r==CTR_CCV_NOT_DETECTED)return"Not detected";if(r==CTR_CCV_ERROR)return"Error";return"Indeterminate";}
#endif
