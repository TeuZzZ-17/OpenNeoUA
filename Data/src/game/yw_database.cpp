#include "game/yw_shell_menus.h"
#include "game/database_session.h"
#include "game/yw_game_ui_internal.h"
#include "locale/locale.h"
#include "system/gpu.h"
#include "system/system.h"
#include <algorithm>
#include <cctype>
#include <sstream>

namespace
{
std::string text(int id) { return Locale::Text::OpenUA(id); }
void fill(SDL_Surface *s,int x,int y,int w,int h,Uint32 color)
{
    if(w<=0||h<=0)return;
    SDL_Rect r{x,y,w,h};SDL_FillSurfaceRect(s,&r,color);
}
void caption(NC_STACK_ypaworld *w,const std::string &s,int x,int y,int width)
{
    CmdStream out;FontUA::select_tileset(&out,15);
    FontUA::set_xpos(&out,x);FontUA::set_ypos(&out,y);
    FontUA::set_txtColor(&out,217,241,245);
    FontUA::FormateClippedText(w->_guiTiles[15],&out,s,width,' ');
    FontUA::set_end(&out);GFX::Engine.ProcessDrawSeq(out);
}
SDL_Surface *captionSurface(DatabaseSession &session,const std::string &value,bool dim=false)
{
    const std::string key=dim?("\x01"+value):value;
    auto found=session.captions.find(key);
    if(found==session.captions.end())
    {
        const SDL_Color color=dim?SDL_Color{108,122,128,255}:SDL_Color{217,241,245,255};
        found=session.captions.emplace(key,TTF_RenderText_Blended(session.detailFont, value.c_str(), 0, color)).first;
    }
    return found->second;
}
// Caption shrunk (never enlarged) to fit a box, keeping its proportions, centered in the box.
void fitCaption(DatabaseSession &session,const std::string &value,int x,int y,int width,int height)
{
    if(value.empty()||width<=0||height<=0||!session.detailFont)return;
    auto *text=captionSurface(session,value);if(!text||text->w<=0||text->h<=0)return;
    const double scale=std::min(1.0,std::min((double)width/text->w,(double)height/text->h));
    const int w=std::max(1,(int)(text->w*scale)),h=std::max(1,(int)(text->h*scale));
    SDL_Rect to{x+(width-w)/2,y+(height-h)/2,w,h};
    if(scale<1.0)SDL_BlitSurfaceScaled(text,nullptr,GFX::Engine.Screen(),&to,SDL_SCALEMODE_LINEAR);
    else SDL_BlitSurface(text,nullptr,GFX::Engine.Screen(),&to);
}
void smallCaption(DatabaseSession &session,const std::string &value,int x,int y,int width,bool fit=false,bool dim=false)
{
    if(value.empty()||width<=0||!session.detailFont)return;
    auto *text=captionSurface(session,value,dim);if(!text)return;
    SDL_Rect from{0,0,std::min(width,text->w),text->h},to{x,y,from.w,from.h};
    if(fit&&text->w>width)SDL_BlitSurfaceScaled(text, nullptr, GFX::Engine.Screen(), &to, SDL_SCALEMODE_NEAREST);
    else SDL_BlitSurface(text,&from,GFX::Engine.Screen(),&to);
}
int smallWidth(DatabaseSession &session,const std::string &value)
{
    int width=0,height=0;
    if(session.detailFont)TTF_GetStringSize(session.detailFont, value.c_str(), 0, &width, &height);
    return width;
}
std::vector<std::string> wrapCaption(DatabaseSession &session,const std::string &value,int width,int maxLines)
{
    std::vector<std::string> result;
    std::istringstream paragraphs(value);std::string paragraph;
    while((int)result.size()<maxLines&&std::getline(paragraphs,paragraph))
    {
        std::istringstream words(paragraph);std::string word,line;
        while(words>>word)
        {
            if(!line.empty()&&smallWidth(session,line+" "+word)>width)
            {result.push_back(line);line.clear();if((int)result.size()>=maxLines)return result;}
            while(smallWidth(session,word)>width&&word.size()>1)
            {
                size_t cut=word.size();
                do {--cut;while(cut>1&&((uint8_t)word[cut]&0xC0)==0x80)--cut;}
                while(cut>1&&smallWidth(session,word.substr(0,cut))>width);
                result.push_back(word.substr(0,cut));word.erase(0,cut);
                if((int)result.size()>=maxLines)return result;
            }
            if(!line.empty())
                line+=" ";
            line+=word;
        }
        result.push_back(line);
    }
    return result;
}
std::string metricLabel(World::Database::Metric m)
{
    using M=World::Database::Metric;
    switch(m)
    {
        case M::Attack:return "Combat Power";
        case M::Defense:return "Defense";
        case M::Health:return "Energy";
        case M::Speed:return "Speed";
        case M::AttackSpeed:return "Combat Speed";
        case M::Radar:return "Radar";
        case M::PowerProduction:return "Power Production";
        default:return "";
    }
}
void visible(NC_STACK_button *panel,int id,bool show,bool clickable=true)
{
    NC_STACK_button::button_66arg b{id,0};
    if(!show){panel->Disable(&b);return;}
    panel->Enable(&b);
    const int i=panel->GetIndexByID(id);
    if(i<0)return;
    if(!clickable)
    {
        panel->buttons[i].w=0;
        panel->buttons[i].h=0;
        panel->field_d8[i].flags&=~(NC_STACK_button::FLAG_PRESSED|NC_STACK_button::FLAG_DOWN);
        panel->field_d8[i].flags|=NC_STACK_button::FLAG_NOPRESS;
    }
    else panel->field_d8[i].flags&=~NC_STACK_button::FLAG_NOPRESS;
}
bool VehicleHasOwnWeapon(const World::TVhclProto &v,size_t weaponCount)
{
    auto valid=[weaponCount](int wid){return wid>=0&&static_cast<size_t>(wid)<weaponCount;};
    if(valid(v.weapon))return true;
    for(int wid:v.extra_weapons)if(wid>0&&valid(wid))return true;
    if(v.mgun_set?valid(v.mgun):(v.mgun_shot_time>0))return true;
    if(v.radial_shot_enable&&valid(v.radial_shot_weapon))return true;
    if(v.orbiter_weapon>0&&valid(v.orbiter_weapon))return true;
    return false;
}
// Label of a Workshop list row (mounted guns align identically to all other elements).
std::string workshopLabel(const NC_STACK_ypaworld &source,const WorkshopRow &r)
{
    if(r.header)return r.id==0?"Host Stations:":r.id==1?"Units:":"Buildings:";
    std::string label=r.category==0?source.GetVhclProtos()[r.id].name:source.GetBuildProtos()[r.id].Name;
    if(r.purchasable)label+=" (Buy)";
    return label;
}
// Pulsing glow over a button bar already drawn: trimmed to the bar's real right edge, light rim around it.
// strong = the brighter Equip variant; otherwise the softer one (Purchase, selected list row).
void glowBar(SDL_Surface *s,int px,int py,int maxW,int ph,bool strong,int pulse)
{
    int barR=std::min(px+maxW-1,s->w-1);
    const int sampleY=std::max(0,std::min(s->h-1,py+ph/2));
    while(barR>px)
    {
        Uint8 r,g,b,a;
        if(SDL_ReadSurfacePixel(s,barR,sampleY,&r,&g,&b,&a)&&(r+g+b)>40)break;
        --barR;
    }
    const int pw=std::max(1,barR-px+1);
    const int x1=std::min(px+pw,s->w),y1=std::min(py+ph,s->h);
    for(int pyi=std::max(0,py);pyi<y1;++pyi)for(int pxi=std::max(0,px);pxi<x1;++pxi)
    {
        Uint8 r,g,b,a;
        if(!SDL_ReadSurfacePixel(s,pxi,pyi,&r,&g,&b,&a))continue;
        const int lum=(r+g+b)/3,textT=std::max(0,std::min(256,(lum-130)*256/45));
        const int addR=strong?(20+pulse*50/255):(10+pulse*25/255);
        const int addG=strong?(60+pulse*80/255):(45+pulse*55/255);
        const int addB=strong?(80+pulse*85/255):(60+pulse*65/255);
        const Uint8 nr=(Uint8)std::min(255,r+(addR*(256-textT)+60*textT)/256);
        const Uint8 ng=(Uint8)std::min(255,g+(addG*(256-textT)+40*textT)/256);
        const Uint8 nb=(Uint8)std::min(255,b+(addB*(256-textT)+30*textT)/256);
        SDL_WriteSurfacePixel(s,pxi,pyi,nr,ng,nb,a);
    }
    const Uint32 glowRim=SDL_MapSurfaceRGB(s,120+pulse*110/255,225+pulse*30/255,255);
    fill(s,px,py,pw,1,glowRim);
    fill(s,px,py+ph-1,pw,1,glowRim);
    fill(s,px,py,1,ph,glowRim);
    fill(s,px+pw-1,py,1,ph,glowRim);
}
// Turns the grey-teal bar already drawn in the rectangle deep blue; the light text on it stays light.
void tintBlue(SDL_Surface *s,int x,int y,int w,int h)
{
    const int x1=std::min(x+w,s->w),y1=std::min(y+h,s->h);
    for(int j=std::max(0,y);j<y1;++j)for(int i=std::max(0,x);i<x1;++i)
    {
        Uint8 r,g,b,a;
        if(!SDL_ReadSurfacePixel(s,i,j,&r,&g,&b,&a))continue;
        const int lum=(r+g+b)/3,t=std::max(0,std::min(256,(lum-125)*256/45)); // 0 bar, 256 text
        const int keep=70+186*t/256;
        SDL_WriteSurfacePixel(s,i,j,(Uint8)(r*keep/256),(Uint8)(g*keep/256),(Uint8)std::min(255,b+60*(256-t)/256),a);
    }
}
// Right-pointing arrowhead whose tip is at (x,y).
void arrowHead(SDL_Surface *s,int x,int y,int size,Uint32 color)
{
    for(int c=0;c<size;++c)
    {
        const int half=size-1-c;
        fill(s,x-size+1+c,y-half,1,2*half+1,color);
    }
}
// count lit blocks, then glow blocks gained in the Workshop (lighter, pulsing with pulse 0..255).
// blue = lit blocks in deep blue (Upgrades Left); nullLine = zero stat drawn as a horizontal cyan line.
int blocks(SDL_Surface *s,int x,int y,int width,int line,int count,int total=10,int glow=0,int pulse=0,bool blue=false,bool nullLine=false)
{
    total=std::max(1,total);
    const int gap=std::max(2,line/5),size=std::max(2,std::min(line/2,(width-(total-1)*gap)/total));
    const int barEnd=x+total*(size+gap)-gap;
    if(nullLine&&!blue&&count<=0&&glow<=0)
    {
        fill(s,x,y+std::max(1,size/2)-1,barEnd-x,2,SDL_MapSurfaceRGB(s,76,145,156));
        return barEnd;
    }
    const Uint32 rimLit=SDL_MapSurfaceRGB(s,52,96,108),rimOff=SDL_MapSurfaceRGB(s,22,42,50);
    const Uint32 fillLit=SDL_MapSurfaceRGB(s,118,193,198),fillOff=SDL_MapSurfaceRGB(s,5,12,16);
    const Uint32 fillBlue=SDL_MapSurfaceRGB(s,44,86,240),rimBlue=SDL_MapSurfaceRGB(s,20,42,140);
    const Uint32 fillGain=SDL_MapSurfaceRGB(s,120+pulse*100/255,225+pulse*30/255,255);
    // A rim eats most of a tiny block and makes a lit one look empty: fill those solid.
    const bool solid=size<5;
    for(int i=0;i<total;++i)
    {
        const bool gained=i>=count&&i<count+glow,lit=i<count;
        if(solid)
            fill(s,x+i*(size+gap),y,size,size,lit?(blue?fillBlue:fillLit):gained?fillGain:rimOff);
        else
        {
            fill(s,x+i*(size+gap),y,size,size,lit?(blue?rimBlue:rimLit):gained?fillGain:rimOff);
            fill(s,x+i*(size+gap)+1,y+1,size-2,size-2,
                 lit?(blue?fillBlue:fillLit):gained?SDL_MapSurfaceRGB(s,215+pulse*40/255,252,255):fillOff);
        }
    }
    return barEnd;
}
// Workshop stat line columns: label, value, blocks, + button, next level cost (all packed to the left).
struct StatColumns { int label, labelW, value, valueW, bar, barW, plus, plusW, cost, costW; };
StatColumns statColumns(DatabaseSession &session,const DatabaseLayout &l)
{
    const int gap=4;StatColumns c;
    // Label and value columns are as wide as their widest possible text, so nothing floats in empty space.
    int labelText=0;
    for(const char *name:{"Deployable Units","Power Production","Combat Speed","Max Placements","Upgrades Left"})
        labelText=std::max(labelText,smallWidth(session,name));
    c.label=l.right+4;c.labelW=labelText+2*gap;c.valueW=smallWidth(session,"10/10")+gap;c.costW=l.width*16/100;
    c.plusW=std::max(l.line+4,l.width*6/100);
    // The bar column is only as wide as the ten blocks really are, so + and costs follow right after them.
    const int natural=10*(l.line/2+std::max(2,l.line/5));
    c.value=c.label+c.labelW;c.bar=c.value+c.valueW+gap;
    c.barW=std::max(10,std::min(natural,l.width-8-c.labelW-c.valueW-c.plusW-c.costW-4*gap));
    c.plus=c.bar+c.barW+2*gap;c.cost=c.plus+c.plusW+gap;
    return c;
}
// Workshop lines of the selected element: the card's bars, the deployable limit,
// the total Score with the glowing blocks, then the upgradable limit. The + is
// offered only on owned elements in the Workshop, for stats with an in-game effect.
void workshopStats(DatabaseSession &s,const NC_STACK_ypaworld &w,int mode,int category,int id,bool owned)
{
    using Workshop::Stat;using M=World::Database::Metric;
    s.statRows.clear();
    if(mode==UserData::DB_DATABASE||id<0||!s.card.valid)return;
    const bool vehicle=category==World::Database::Vehicle;
    const auto *v=vehicle?&s.definitions->GetVhclProtos()[id]:nullptr;
    const auto *b=vehicle?nullptr:&s.definitions->GetBuildProtos()[id];
    const bool gun=vehicle&&v->model_id==BACT_TYPES_GUN;
    const bool armed=vehicle&&VehicleHasOwnWeapon(*v,s.definitions->GetWeaponsProtos().size());
    const auto vehicleLevels=w.GetVehicleLevels(id);const auto buildingLevels=w.GetBuildingLevels(id);
    auto level=[&](Stat st){return vehicle?vehicleLevels.Get(st):buildingLevels.Get(st);};
    // A vehicle takes at most Workshop::MaxUpgrades upgrades in total: no +, no cost once they are used up.
    const int left=vehicle?vehicleLevels.Left():Workshop::MaxUpgrades;
    const int64_t n=Workshop::UnitCost(vehicle?v->upgrade_cost:b->upgrade_cost,
        vehicle?v->upgrade_cost_defined:b->upgrade_cost_defined,s.catalog.BaseScore(category,id));
    auto add=[&](Stat st,const std::string &label,int base,int glow,int total,const std::string &value,bool sold){
        WorkshopStatRow r;r.stat=st;r.label=label;r.base=base;r.glow=glow;r.total=total;r.value=value;
        r.upgradable=mode==UserData::DB_WORKSHOP&&owned&&sold;
        const bool fullBar=total>0&&base+glow>=total;
        r.maxed=r.upgradable&&(level(st)>=Workshop::MaxLevel(st)||fullBar);
        if(r.upgradable&&!r.maxed&&left>0)r.cost=Workshop::LevelCost(n,level(st)+1);
        s.statRows.push_back(r);
    };
    for(const auto &rating:s.card.ratings)
    {
        Stat st;
        switch(rating.kind)
        {
            case M::Attack:st=Stat::Attack;break;
            case M::Defense:st=Stat::Defense;break;
            case M::Health:st=Stat::Energy;break;
            case M::Speed:st=Stat::Speed;break;
            case M::AttackSpeed:st=Stat::AttackSpeed;break;
            case M::Radar:st=Stat::Radar;break;
            default:continue;
        }
        const bool sold=vehicle&&!(gun&&st==Stat::Speed)&&!((st==Stat::Attack||st==Stat::AttackSpeed)&&!armed);
        add(st,metricLabel(rating.kind),std::max(0,rating.blocks),rating.upgraded,10,
            rating.blocks<0?fmt::sprintf("%.0f",rating.value):"",sold);
        s.statRows.back().nullBar=rating.value<=0.0&&rating.blocks<=0&&rating.upgraded<=0;
    }
    if(!vehicle)
    {
        // Buildings only show Power Production as an informational bar; only Max Placements (and mounted guns) can be upgraded.
        for(const auto &rating:s.card.ratings)if(rating.kind==M::PowerProduction)
        {
            WorkshopStatRow r;
            r.stat=Stat::Count;r.label=metricLabel(rating.kind);
            r.base=std::max(0,rating.blocks);r.total=10;
            r.value=rating.value>0.0?fmt::sprintf("%.0f",rating.value):"";
            r.nullBar=rating.value<=0.0&&rating.blocks<=0;
            size_t at=0;
            for(size_t i=0;i<s.statRows.size();++i)if(s.statRows[i].stat==Stat::Energy)at=i+1;
            s.statRows.insert(s.statRows.begin()+at,r);
            break;
        }
    }
    if(vehicle&&!gun&&v->max_active_at_once>0)
    {
        // The number is the current limit; level 9 removes it, so the value reads ∞.
        const int l=level(Stat::Deploy),limit=Workshop::DeployLimit(v->max_active_at_once,l);
        add(Stat::Deploy,"Deployable Units",1,l,10,
            limit==0?"\xE2\x88\x9E":std::to_string(limit),true);
    }
    add(Stat::Count,"Score",s.card.score,s.card.scoreUpgraded,10,"",false);
    if(vehicle&&owned)
    {
        // Starts full and empties with every upgrade bought; drawn in deep blue.
        add(Stat::Count,"Upgrades Left",left,0,Workshop::MaxUpgrades,
            std::to_string(left)+"/"+std::to_string(Workshop::MaxUpgrades),false);
        s.statRows.back().blue=true;
    }
    if(!vehicle&&b->max_placements>0)
    {
        const int l=level(Stat::Placements);
        add(Stat::Placements,"Max Placements",1,l,Workshop::MaxLevel(Stat::Placements)+1,
            std::to_string(Workshop::PlacementLimit(b->max_placements,l)),true);
    }
    if(s.statRows.size()>DatabaseLayout::StatRows)s.statRows.resize(DatabaseLayout::StatRows);
}
}

void NC_STACK_ypaworld::ResetWorkshopProfile()
{
    _workshopOwned.clear();
    _workshopHost=WorkshopResistanceHost;
    _workshopBuildings.clear();
    _workshopVehicleLevels.clear();
    _workshopBuildingLevels.clear();
}

// Ownership only grows: every vehicle (not Host Station) and building enabled for the Resistance joins the profile.
void NC_STACK_ypaworld::WorkshopCollectOwned()
{
    const uint8_t bit=1<<WorkshopResistanceOwner;
    for(size_t id=0;id<_vhclProtos.size();++id)
    {
        const auto &p=_vhclProtos[id];
        if(p.Index>=0&&(p.disable_enable_bitmask&bit)&&p.model_id!=BACT_TYPES_ROBO)_workshopOwned.insert((int)id);
    }
    for(size_t id=0;id<_buildProtos.size();++id)
        if(_buildProtos[id].Index>=0&&(_buildProtos[id].EnableMask&bit))_workshopBuildings.insert((int)id);
}

// Owned vehicles with the Host Stations first; the Resistance Host Station is always owned.
std::vector<int> NC_STACK_ypaworld::WorkshopOwnedVehicles() const
{
    std::set<int> ids=_workshopOwned;
    if(WorkshopResistanceHost<(int)_vhclProtos.size()&&_vhclProtos[WorkshopResistanceHost].Index>=0)ids.insert(WorkshopResistanceHost);
    std::vector<int> hosts,units;
    for(int id:ids)
    {
        if(id<0||id>=(int)_vhclProtos.size()||_vhclProtos[id].Index<0)continue;
        (_vhclProtos[id].model_id==BACT_TYPES_ROBO?hosts:units).push_back(id);
    }
    hosts.insert(hosts.end(),units.begin(),units.end());
    return hosts;
}

bool NC_STACK_ypaworld::WorkshopPurchase(int id,uint64_t cost,bool host)
{
    if(!IsPlasmaCurrencyEnabled()||!_GameShell||_GameShell->UserName.empty()||
       id<0||id>=(int)_vhclProtos.size()||_vhclProtos[id].Index<0||
       _vhclProtos[id].purchase_cost<0||(uint64_t)_vhclProtos[id].purchase_cost!=cost||
       _workshopOwned.count(id)||cost>_plasmaCurrencyBank)return false;
    const auto oldBank=_plasmaCurrencyBank;
    _plasmaCurrencyBank-=cost;_workshopOwned.insert(id);
    if(!SaveSettings(_GameShell,fmt::sprintf("%s/user.txt",_GameShell->UserName),World::SDF_ALL))
    {_workshopOwned.erase(id);_plasmaCurrencyBank=oldBank;return false;}
    if(!host&&_levelInfo.UserMask)
        _vhclProtos[id].disable_enable_bitmask|=_levelInfo.UserMask;
    return true;
}

// New Debug only (the caller checks it): adds Plasma to the profile bank and saves, rolled back on failure.
bool NC_STACK_ypaworld::WorkshopDebugPlasma(uint64_t amount)
{
    if(!IsPlasmaCurrencyEnabled()||!_GameShell||_GameShell->UserName.empty())return false;
    const auto oldBank=_plasmaCurrencyBank;
    _plasmaCurrencyBank+=std::min(amount,std::numeric_limits<uint64_t>::max()-oldBank);
    if(SaveSettings(_GameShell,fmt::sprintf("%s/user.txt",_GameShell->UserName),World::SDF_ALL))return true;
    _plasmaCurrencyBank=oldBank;return false;
}

bool NC_STACK_ypaworld::WorkshopEquip(int id)
{
    if(!IsPlasmaCurrencyEnabled()||!_GameShell||_GameShell->UserName.empty()||
       (!_workshopOwned.count(id)&&id!=WorkshopResistanceHost)||id<0||id>=(int)_vhclProtos.size()||
       _vhclProtos[id].model_id!=BACT_TYPES_ROBO)return false;
    const int previous=_workshopHost;_workshopHost=id;
    if(SaveSettings(_GameShell,fmt::sprintf("%s/user.txt",_GameShell->UserName),World::SDF_ALL))return true;
    _workshopHost=previous;return false;
}

// One level more for an owned element; the caller prices it (LevelCost of UnitCost). Saved at once,
// rolled back if the profile cannot be written. Guns are reached only through owned parents.
bool NC_STACK_ypaworld::WorkshopUpgrade(int category,int id,Workshop::Stat stat,int64_t cost)
{
    using Workshop::Stat;
    if(!IsPlasmaCurrencyEnabled()||!_GameShell||_GameShell->UserName.empty()||cost<0||(uint64_t)cost>_plasmaCurrencyBank)return false;
    if(category==2)
    {
        // Buildings only upgrade Max Placements (attached guns are upgraded as their own vehicle rows).
        if(id<0||id>=(int)_buildProtos.size()||!_workshopBuildings.count(id)||
           stat!=Stat::Placements||_buildProtos[id].max_placements<=0)return false;
        auto levels=GetBuildingLevels(id);const int level=levels.Get(stat);
        if(level>=Workshop::MaxLevel(stat))return false;
        const auto old=_workshopBuildingLevels;const auto oldBank=_plasmaCurrencyBank;
        levels.Set(stat,level+1);_workshopBuildingLevels[id]=levels;_plasmaCurrencyBank-=cost;
        if(SaveSettings(_GameShell,fmt::sprintf("%s/user.txt",_GameShell->UserName),World::SDF_ALL))return true;
        _workshopBuildingLevels=old;_plasmaCurrencyBank=oldBank;return false;
    }
    if(category!=0||id<0||id>=(int)_vhclProtos.size()||_vhclProtos[id].Index<0||
       stat==Stat::Placements||stat==Stat::Count)return false;
    if((stat==Stat::Attack||stat==Stat::AttackSpeed)&&!VehicleHasOwnWeapon(_vhclProtos[id],_weaponProtos.size()))return false;
    const bool owned=_workshopOwned.count(id)||id==WorkshopResistanceHost||_vhclProtos[id].model_id==BACT_TYPES_GUN;
    if(!owned)return false;
    auto levels=GetVehicleLevels(id);const int level=levels.Get(stat);
    // Max upgrades per vehicle, summed over all its stats.
    if(level>=Workshop::MaxLevel(stat)||levels.Left()<=0)return false;
    const auto old=_workshopVehicleLevels;const auto oldBank=_plasmaCurrencyBank;
    levels.Set(stat,level+1);_workshopVehicleLevels[id]=levels;_plasmaCurrencyBank-=cost;
    if(SaveSettings(_GameShell,fmt::sprintf("%s/user.txt",_GameShell->UserName),World::SDF_ALL))return true;
    _workshopVehicleLevels=old;_plasmaCurrencyBank=oldBank;return false;
}

void UserData::ShowDatabaseMenu()
{
    if(!database_button)return;
    ReleaseDatabasePreview();db_session=std::make_shared<DatabaseSession>();
    db_session->LoadResources();db_session->LoadDefinitions(*p_YW);
    db_mode=DB_DATABASE;db_tab=0;db_page=0;db_selected=0;db_text_scroll=0;
    titel_button->HideScreen();EnvMode=ENVMODE_DATABASE;
    PopulateDatabasePage();database_button->ShowScreen();
}
void UserData::ShowWorkshopMenu()
{
    if(!p_YW->IsPlasmaCurrencyEnabled()||!database_button)return;
    ShowDatabaseMenu();db_mode=DB_WORKSHOP;EnvMode=ENVMODE_WORKSHOP;
    db_session->LoadWorkshopList(*p_YW);PopulateDatabasePage();
}
void UserData::CloseDatabaseMenu()
{
    ReleaseDatabasePreview();database_button->HideScreen();
    titel_button->ShowScreen();EnvMode=ENVMODE_TITLE;
}
void UserData::ReleaseDatabasePreview()
{
    db_session.reset();db_entry_tab=-1;db_entry_id=-1;
}
void UserData::PopulateDatabasePage()
{
    if(!database_button||!db_session||!db_session->definitions)return;
    const bool workshop=db_mode!=DB_DATABASE;
    const auto l=DatabaseLayout::For(*p_YW,workshop);
    const auto &source=*db_session->definitions;
    const auto &entries=db_session->catalog.Entries(workshop?0:db_tab);
    const auto &rows=db_session->workshopRows;
    const int total=workshop?(int)rows.size():(int)entries.size();
    const int pageRows=l.rows;
    const int pages=std::max(1,(total+pageRows-1)/pageRows);
    db_page=std::max(0,std::min(db_page,pages-1));
    const int available=std::min(pageRows,total-db_page*pageRows);
    db_selected=std::max(0,std::min(db_selected,std::max(0,available-1)));
    if(workshop&&total>0)
    {
        // A group title is never the selection: take the element below it (or above, at the end).
        int index=db_page*pageRows+db_selected;
        while(index<total-1&&rows[index].header)++index;
        while(index>0&&rows[index].header)--index;
        db_page=index/pageRows;db_selected=index%pageRows;
    }
    const int top=0,half=p_YW->_screenSize.x/2;
    if(workshop)
    {
        NC_STACK_button::button_arg76 pos{UIWidgets::DB_BTN_UNITS,0,top,(int16_t)p_YW->_screenSize.x};
        database_button->setXYWidth(&pos);
        visible(database_button,UIWidgets::DB_BTN_UNITS,true,false);
        database_button->SetText(UIWidgets::DB_BTN_UNITS,"Workshop");
        visible(database_button,UIWidgets::DB_BTN_BUILDINGS,false);
    }
    else
    {
        NC_STACK_button::button_arg76 posU{UIWidgets::DB_BTN_UNITS,0,top,(int16_t)half};
        NC_STACK_button::button_arg76 posB{UIWidgets::DB_BTN_BUILDINGS,(int16_t)half,top,(int16_t)(p_YW->_screenSize.x-half)};
        database_button->setXYWidth(&posU);database_button->setXYWidth(&posB);
        visible(database_button,UIWidgets::DB_BTN_UNITS,true);
        visible(database_button,UIWidgets::DB_BTN_BUILDINGS,true);
        database_button->SetText(UIWidgets::DB_BTN_UNITS,text(Locale::OUA_DB_UNITS));
        database_button->SetText(UIWidgets::DB_BTN_BUILDINGS,text(Locale::OUA_DB_BUILDINGS));
    }
    NC_STACK_button::button_arg76 pagePos;pagePos.butID=UIWidgets::DB_LABEL_PAGE;pagePos.xpos=-1;
    pagePos.ypos=workshop?2*l.line:l.line;pagePos.width=-1;database_button->setXYWidth(&pagePos);
    db_session->LoadDetailFont(std::max(8,l.detailLine-3));
    // "Workshop  Page 1/10  (190 Entries)"; the word "Page" is dropped when the line would not fit the list width.
    const std::string title=workshop?"Workshop":(db_tab==0?"Units":"Buildings");
    std::string pageLine=fmt::sprintf("%s  Page %d/%d  (%d Entries)",title,db_page+1,pages,total);
    if(smallWidth(*db_session,pageLine)>l.listWidth-8)pageLine=fmt::sprintf("%s  %d/%d  (%d Entries)",title,db_page+1,pages,total);
    database_button->SetText(UIWidgets::DB_LABEL_PAGE,pageLine);
    auto name=[&](int category,int id){return category==0?source.GetVhclProtos()[id].name:source.GetBuildProtos()[id].Name;};
    for(int row=0;row<DatabaseLayout::MaxRows;++row)
    {
        const int index=db_page*pageRows+row;std::string label=" ";
        if(row<pageRows&&index<total)
        {
            if(!workshop)label=name(db_tab,entries[index]);
            else label=workshopLabel(source,rows[index]);
        }
        NC_STACK_button::button_arg76 pos;pos.butID=DatabaseLayout::ListButton+row;pos.xpos=-1;
        pos.ypos=l.listTop+row*l.line;pos.width=-1;database_button->setXYWidth(&pos);
        database_button->SetText(DatabaseLayout::ListButton+row,label);
        const bool isHeader=workshop&&row<pageRows&&index<total&&rows[index].header;
        visible(database_button,DatabaseLayout::ListButton+row,row<pageRows&&index<total,!isHeader);
    }
    const int selected=db_page*pageRows+db_selected;
    int category=workshop?0:db_tab,id=-1;bool purchasable=false;
    if(total>0)
    {
        if(!workshop)id=entries[selected];
        else if(!rows[selected].header){category=rows[selected].category;id=rows[selected].id;purchasable=rows[selected].purchasable;}
    }
    if(workshop)db_tab=category;
    // The Workshop card shows the profile's levels on the parent and its mounted guns.
    auto describe=[&]{
        World::Database::Overlay overlay;
        overlay.vehicles=p_YW->_workshopVehicleLevels;overlay.buildings=p_YW->_workshopBuildingLevels;
        db_session->card=db_session->catalog.Describe(source,category,id,workshop?&overlay:nullptr);
    };
    if(db_entry_tab!=category||db_entry_id!=id)
    {
        db_text_scroll=0;db_entry_tab=category;db_entry_id=id;
        db_session->angle=0;db_session->rotationTime=0;
        db_session->flashStatRow=-1;
        db_session->preview.Clear();db_session->StopAudio();
        if(id>=0)
        {
            describe();
            if(db_session->loaded)db_session->preview.Select(*db_session->resources,source,category,id);
            const auto *sound=category==0?&source.GetVhclProtos()[id].sndFX[World::TVhclProto::SND_NORMAL]:&source.GetBuildProtos()[id].SndFX;
            db_session->SelectAudio(sound,true);
        }
        else db_session->card=World::Database::Card();
    }
    // Same element after an upgrade: only the card is refreshed, the model keeps turning.
    else if(id>=0&&workshop)describe();
    workshopStats(*db_session,*p_YW,db_mode,category,id,!purchasable);
    const auto columns=statColumns(*db_session,l);
    const auto &stats=db_session->statRows;
    for(int i=0;i<DatabaseLayout::StatRows;++i)
    {
        const bool show=workshop&&i<(int)stats.size()&&stats[i].upgradable;
        if(show)
        {
            NC_STACK_button::button_arg76 pos;pos.butID=DatabaseLayout::PlusButton+i;pos.xpos=columns.plus;
            pos.ypos=l.statsTop+i*l.line;pos.width=columns.plusW;database_button->setXYWidth(&pos);
        }
        visible(database_button,DatabaseLayout::PlusButton+i,show);
        if(!show)continue;
        if(stats[i].cost<0||(uint64_t)stats[i].cost>p_YW->GetPlasmaCurrencyBank())
        {NC_STACK_button::button_66arg b{DatabaseLayout::PlusButton+i,1};database_button->Disable(&b);}
    }
    // The Workshop sells unowned units and Host Stations, and equips owned Host Stations.
    std::string action;bool enabled=true;
    if(workshop&&id>=0&&category==0&&rows[selected].parent<0)
    {
        const auto &p=source.GetVhclProtos()[id];
        if(purchasable)
        {action="Purchase "+std::to_string(p.purchase_cost);enabled=(uint64_t)p.purchase_cost<=p_YW->GetPlasmaCurrencyBank();}
        else if(p.model_id==BACT_TYPES_ROBO&&p_YW->GetWorkshopHost()!=id)
        {action="Equip";enabled=true;}
    }
    visible(database_button,UIWidgets::DB_BTN_PURCHASE,!action.empty());
    if(!action.empty())
    {
        database_button->SetText(UIWidgets::DB_BTN_PURCHASE,action);
        if(!enabled){NC_STACK_button::button_66arg b{UIWidgets::DB_BTN_PURCHASE,1};database_button->Disable(&b);}
    }
    PopulateDetailPane();
}
void UserData::PopulateDetailPane()
{
    if(!db_session)return;
    db_session->text.clear();db_session->weaponRows.clear();db_session->versusRows.clear();if(db_entry_id<0)return;
    const auto &card=db_session->card;
    std::string body;
    auto add=[&](const std::string &label,const std::string &value){body+=label+": "+value+"\n";};
    add(db_tab==0?"Vehicle":"Building",std::to_string(db_entry_id));
    if(!card.className.empty())add("Class",card.className);
    if(card.productionCost>=0)add("Production Cost",std::to_string(card.productionCost));
    if(card.purchaseCost>=0&&db_mode==DB_DATABASE)add("Purchase Cost",std::to_string(card.purchaseCost));
    if(card.guns>0)add("Guns",std::to_string(card.guns));
    if(card.healingPower>0)add("Healing Power",fmt::sprintf("%g",(double)card.healingPower));
    if(card.guardians>0)add("Guardians",std::to_string(card.guardians));

    const auto l=DatabaseLayout::For(*p_YW,db_mode!=DB_DATABASE);
    if(!card.weapons.empty())
    {
        std::string weapons;
        for(int wid:card.weapons)
        {
            if(!weapons.empty())weapons+=", ";
            weapons+=db_session->definitions->GetWeaponsProtos()[wid].name;
        }
        add("Weapon",weapons);
    }
    db_session->text=wrapCaption(*db_session,body,l.width-12,1024);
    db_text_scroll=0;
}
void UserData::HandleDatabaseInput()
{
    if(!db_session)return;
    const auto result=database_button->ProcessWidgetsEvents(Input);
    const int key=Input->KbdLastHit;
    if((result&&result.code==UIWidgets::DB_UP_BACK)||key==Input::KC_ESCAPE){CloseDatabaseMenu();return;}
    const bool workshop=db_mode!=DB_DATABASE;
    const int rows=DatabaseLayout::For(*p_YW,workshop).rows;bool change=false;
    const auto &list=db_session->workshopRows;
    // New Debug F1 in the Workshop: +10000 Plasma on the profile bank.
    if(workshop&&key==Input::KC_F1&&System::IniConf::IsGameNewDebugEnabled())
    {
        if(!p_YW->WorkshopDebugPlasma(10000))db_session->Say("Could not save Plasma",GlobalTime);
        change=true;
    }
    auto header=[&](int index){return workshop&&index>=0&&index<(int)list.size()&&list[index].header;};
    // After a purchase the element moves to its owned group: keep it selected.
    auto reselect=[&](int category,int id){
        for(size_t i=0;i<list.size();++i)
            if(!list[i].header&&list[i].parent<0&&list[i].category==category&&list[i].id==id){db_page=i/rows;db_selected=i%rows;break;}
    };
    if(result)
    {
        if(result.code==UIWidgets::DB_UP_UNITS||result.code==UIWidgets::DB_UP_BUILDINGS)
        {
            if(!workshop)
            {
                db_tab=result.code==UIWidgets::DB_UP_UNITS?0:2;
                db_page=0;db_selected=0;change=true;
            }
        }
        else if(result.code>=DatabaseLayout::ListEvent&&result.code<DatabaseLayout::ListEvent+rows)
        {
            const int row=result.code-DatabaseLayout::ListEvent;
            if(!header(db_page*rows+row)){db_selected=row;change=true;}
        }
        else if(workshop&&result.code>=DatabaseLayout::PlusEvent&&result.code<DatabaseLayout::PlusEvent+DatabaseLayout::StatRows&&db_entry_id>=0)
        {
            const int i=result.code-DatabaseLayout::PlusEvent;
            if(i<(int)db_session->statRows.size()&&db_session->statRows[i].upgradable&&db_session->statRows[i].cost>=0)
            {
                const auto row=db_session->statRows[i];
                if((uint64_t)row.cost>p_YW->GetPlasmaCurrencyBank())db_session->Say("Insufficient Plasma",GlobalTime);
                else if(p_YW->WorkshopUpgrade(db_entry_tab,db_entry_id,row.stat,row.cost))
                {
                    db_session->Say(row.label+" upgraded",GlobalTime);
                    db_session->flashStatRow=i;db_session->flashStatTime=GlobalTime;
                    p_YW->PlayConfiguredWorkshopUpgradeSound();
                }
                else db_session->Say("Could not save upgrade",GlobalTime);
                change=true;
            }
        }
        else if(workshop&&result.code==UIWidgets::DB_UP_PURCHASE&&db_entry_id>=0&&db_entry_tab==0)
        {
            const int id=db_entry_id;const auto &p=db_session->definitions->GetVhclProtos()[id];
            const bool host=p.model_id==BACT_TYPES_ROBO;
            const int index=db_page*rows+db_selected;
            const bool forSale=index<(int)list.size()&&list[index].purchasable;
            if(!forSale)
            {
                if(p_YW->WorkshopEquip(id))
                {
                    db_session->Say("Host Station equipped",GlobalTime);
                    p_YW->PlayConfiguredWorkshopEquipSound();
                }
                else db_session->Say("Could not save selection",GlobalTime);
            }
            else if(p.purchase_cost<0||(uint64_t)p.purchase_cost>p_YW->GetPlasmaCurrencyBank())db_session->Say("Insufficient Plasma",GlobalTime);
            else if(p_YW->WorkshopPurchase(id,p.purchase_cost,host))
            {
                db_session->Say(host?"Host Station unlocked":"Unit unlocked",GlobalTime);
                db_session->LoadWorkshopList(*p_YW);reselect(0,id);db_entry_id=-1;
            }
            else db_session->Say("Could not save purchase",GlobalTime);
            change=true;
        }
    }
    const int direction=(key==Input::KC_LEFT||(result&&result.code==UIWidgets::DB_UP_PREV))?-1:
                        (key==Input::KC_RIGHT||(result&&result.code==UIWidgets::DB_UP_NEXT))?1:0;
    if(direction){db_page+=direction;db_selected=0;change=true;}
    if(key==Input::KC_UP||key==Input::KC_DOWN)
    {
        const int step=key==Input::KC_UP?-1:1;
        db_selected+=step;
        if(header(db_page*rows+db_selected))db_selected+=step;
        change=true;
    }
    if(change)PopulateDatabasePage();
}
void UserData::RenderDatabaseEntryMedia()
{
    if(!db_session)return;
    const bool workshop=db_mode!=DB_DATABASE;
    const auto l=DatabaseLayout::For(*p_YW,workshop);auto *surface=GFX::Engine.Screen();if(!surface)return;
    SDL_Rect oldClip;SDL_GetSurfaceClipRect(surface,&oldClip);SDL_SetSurfaceClipRect(surface,nullptr);
    const auto body=SDL_MapSurfaceRGB(surface,5,12,16),edge=SDL_MapSurfaceRGB(surface,48,91,103);
    const auto &card=db_session->card;
    // The weapon strip appears only when at least one weapon has a wireframe.
    std::vector<NC_STACK_skeleton *> wires;
    for(int wid:card.weapons)
        if(auto *wire=db_session->definitions->GetWeaponsProtos()[wid].wireframe)wires.push_back(wire);
    const int modelHeight=l.previewHeight-(wires.empty()?0:2*l.detailLine);
    // Opaque reading panels keep text legible over either authored background.
    const int panelTop=(workshop?2:1)*l.line;
    fill(surface,l.right-4,panelTop,l.width+4,l.bottom-panelTop,body);
    fill(surface,l.right,l.previewTop,l.previewWidth,l.previewHeight,edge);
    fill(surface,l.right+1,l.previewTop+1,l.previewWidth-2,l.previewHeight-2,
         db_session->preview.Available()?SDL_MapSurfaceRGBA(surface,0,0,0,0):body);
    if(db_session->preview.Available())
    {
        const int step=std::max(0,std::min(250,(int)DTime));db_session->rotationTime+=step;
        db_session->angle=(db_session->rotationTime/40)%360;
        TF::TForm3D camera;camera.Scale=vec3d(1.0);camera.SclRot=mat3x3::Ident();camera.CalcGlobal();
        auto *previous=TF::Engine.GetViewPoint();TF::Engine.SetViewPoint(&camera);
        GFX::Engine.SetFBOBlending(1);GFX::Engine.BeginScene();
        baseRender_msg arg;arg.frameTime=step;arg.globTime=GlobalTime;arg.minZ=1;arg.maxZ=32000;
        const double fraction=std::max(0.05,std::min((double)l.previewWidth/p_YW->_screenSize.x,(double)modelHeight/p_YW->_screenSize.y));
        const double distance=db_session->preview.Radius()*1.35/fraction;
        const double x=(2.0*(l.right+l.previewWidth/2.0)/p_YW->_screenSize.x-1.0)*distance;
        const double y=(2.0*(l.previewTop+modelHeight/2.0)/p_YW->_screenSize.y-1.0)*distance;
        const auto position=db_session->preview.FitPosition(vec3d(x,y,distance),
            vec2d((double)l.previewWidth/p_YW->_screenSize.x,(double)modelHeight/p_YW->_screenSize.y),db_session->angle,-18);
        db_session->preview.Render(arg,position,db_session->angle,-18,true,true,true);
        // Keep ground plates and wide mounts inside the preview frame.
        const auto target=System::GetResolution();
        const GPU::Rect clip{(l.right+1)*target.x/p_YW->_screenSize.x,(l.previewTop+1)*target.y/p_YW->_screenSize.y,
                             (l.previewWidth-2)*target.x/p_YW->_screenSize.x,(modelHeight-2)*target.y/p_YW->_screenSize.y};
        GPU::SetScissor(&clip);GFX::Engine.Rasterize();GPU::SetScissor(nullptr);GFX::Engine.EndScene();GFX::Engine.SetFBOBlending(0);TF::Engine.SetViewPoint(previous);
    }
    else caption(p_YW,text(Locale::OUA_DB_PREVIEW_UNAVAILABLE),l.right+8,l.previewTop+l.previewHeight/2,l.previewWidth-16);
    caption(p_YW,card.valid?card.name:text(Locale::OUA_DB_NO_ENTRY),l.right,2*l.line,l.previewWidth);
    if(card.valid&&card.icon&&db_session->icons&&db_session->icons->img)
    {
        const auto &font=*db_session->icons;
        SDL_Rect source=font.Glyph(card.icon);
        if(source.w>0&&source.h>0)
        {
            const int size=std::max(l.line,2*l.detailLine);
            const int width=std::max(1,size*source.w/source.h);
            SDL_Rect target{l.right+l.previewWidth-width-6,l.previewTop+6,width,size};
            SDL_BlitSurfaceScaled(font.Page(card.icon), &source, surface, &target, SDL_SCALEMODE_NEAREST);
        }
    }
    if(!workshop&&card.valid)
    {
        // Same slots for units and buildings: the bars from the top, Score right below the last bar.
        auto slot=[&](int i,const std::string &label,int count,double value){
            const int top=l.previewTop+i*l.statLine;
            smallCaption(*db_session,label,l.statsLeft,top,l.statsWidth);
            if(count>=0)blocks(surface,l.statsLeft,top+l.detailLine+1,l.statsWidth,l.detailLine,count,10,0,0,false,value<=0.0);
            else smallCaption(*db_session,fmt::sprintf("%.0f",value),l.statsLeft,top+l.detailLine,l.statsWidth);
        };
        for(size_t i=0;i<card.ratings.size()&&i<DatabaseLayout::StatSlots;++i)
            slot((int)i,metricLabel(card.ratings[i].kind),card.ratings[i].blocks,card.ratings[i].value);
        slot((int)std::min<size_t>(card.ratings.size(),DatabaseLayout::StatSlots),"Score",card.score,0);
    }
    int textTop=l.textTop;
    if(workshop)
    {
        // One line per stat: label, value, blocks (gained ones glow), + button, next level cost.
        const auto c=statColumns(*db_session,l);
        const int t=(int)(GlobalTime%1200),pulse=(t<600?t:1200-t)*255/600;
        const int size=l.detailLine-2;
        for(size_t i=0;i<db_session->statRows.size();++i)
        {
            const auto &row=db_session->statRows[i];
            const int top=l.statsTop+(int)i*l.line,mid=top+(l.line-l.detailLine)/2;
            smallCaption(*db_session,row.label,c.label,mid,c.labelW-4,true);
            // Value column: the count for Deployable Units, Max Placements and Upgrades Left,
            // otherwise the lit blocks out of the total (gained ones included), e.g. 6/10.
            const bool counted=row.stat==Workshop::Stat::Deploy||row.stat==Workshop::Stat::Placements||row.blue;
            // A stat drawn as a flat line (value 0, no blocks) reads 0/0.
            const bool flat=row.nullBar&&!row.blue&&row.base<=0&&row.glow<=0;
            smallCaption(*db_session,counted?row.value:flat?std::string("0/0"):
                         std::to_string(std::min(row.total,row.base+row.glow))+"/"+std::to_string(row.total),
                         c.value,mid,c.valueW,true);
            blocks(surface,c.bar,top+l.line/4,c.barW,l.line,row.base,row.total,row.glow,pulse,row.blue,row.nullBar);
            if(row.upgradable)
            {
                // The + widget sits under the opaque panel: draw its face here (greyed + when locked, brief flash on upgrade).
                const bool active=row.cost>=0&&(uint64_t)row.cost<=p_YW->GetPlasmaCurrencyBank();
                int flash=0;
                if(db_session->flashStatRow==(int)i&&GlobalTime-db_session->flashStatTime<DatabaseSession::FlashMs)
                    flash=255-(int)((GlobalTime-db_session->flashStatTime)*255/DatabaseSession::FlashMs);
                auto blend=[&](int base,int hi){return base+(hi-base)*flash/255;};
                // A stat at its top level (or full 10/10 bar) shows a glowing MAX in place of the +.
                const int rimR=row.maxed?120+pulse*100/255:active?48:56;
                const int rimG=row.maxed?225+pulse*30/255:active?91:70;
                const int rimB=row.maxed?255:active?103:76;
                const int filR=row.maxed?24+pulse*20/255:active?24:18;
                const int filG=row.maxed?58+pulse*40/255:active?58:24;
                const int filB=row.maxed?66+pulse*40/255:active?66:28;
                const Uint32 rim=SDL_MapSurfaceRGB(surface,blend(rimR,240),blend(rimG,255),blend(rimB,255));
                const Uint32 fillCol=SDL_MapSurfaceRGB(surface,blend(filR,135),blend(filG,235),blend(filB,255));
                fill(surface,c.plus,top+1,c.plusW,l.line-2,rim);
                fill(surface,c.plus+1,top+2,c.plusW-2,l.line-4,fillCol);
                // The label is scaled down to stay inside the square.
                if(row.maxed)fitCaption(*db_session,"MAX",c.plus+3,top+3,c.plusW-6,l.line-6);
                else smallCaption(*db_session,"+",c.plus+(c.plusW-smallWidth(*db_session,"+"))/2,mid,c.plusW,false,!active&&flash==0);
            }
            if(row.upgradable&&row.cost>=0)
            {
                if(auto *icon=StatusIconLoad(StatusIconPlasmaPath(p_YW),size,size))
                    StatusIconRenderBitmap(p_YW,icon,c.cost,mid,size);
                smallCaption(*db_session,std::to_string((long long)row.cost),c.cost+size+3,mid,c.costW-size-3,true);
            }
        }
        textTop=l.statsTop+(int)db_session->statRows.size()*l.line+6;
    }
    fill(surface,l.right,textTop-3,l.width,1,edge);
    // Facts and matchups span the full width; the description follows under
    // its own rule, so a long text never squeezes the numbers.
    int y=textTop;
    for(const auto &line:db_session->text)
    {
        if(y+l.detailLine>l.bottom)break;
        smallCaption(*db_session,line,l.right+4,y,l.width-8);
        if(line.find("Purchase Cost:")==0||line.find("Production Cost:")==0)
        {
            const int size=l.detailLine-2;
            if(auto *icon=StatusIconLoad(StatusIconPlasmaPath(p_YW),size,size))
                StatusIconRenderBitmap(p_YW,icon,l.right+8+smallWidth(*db_session,line),y,size);
        }
        y+=l.detailLine;
    }
    if(!card.versus.empty())
    {
        const int count=(int)card.versus.size();
        y+=l.detailLine/2;
        const int available=l.bottom-y;
        // Widen the grid only when needed to keep every authored class, and only
        // while a class label still reads; then compress the row step and finally
        // the bar, so a small screen never drops a matchup.
        int vsColumns=4;
        while(vsColumns<count&&
              (count+vsColumns-1)/vsColumns*(l.detailLine+10)>available&&
              (l.width-8)/(vsColumns+1)>=l.detailLine*7)
            ++vsColumns;
        const int vsRows=(count+vsColumns-1)/vsColumns,width=(l.width-8)/vsColumns;
        int vsStep=l.detailLine+10,barH=std::max(4,l.detailLine/2+1);
        if(vsRows*vsStep>available)
        {
            vsStep=std::max(l.detailLine+1,available/vsRows);
            barH=std::max(1,std::min(barH,vsStep-l.detailLine-1));
        }
        for(size_t i=0;i<card.versus.size();++i)
        {
            const int x=l.right+4+(int)(i%vsColumns)*width,top=y+(int)(i/vsColumns)*vsStep;
            if(top+l.detailLine>l.bottom)break;
            std::string name=card.versus[i].first=="robo"?std::string("Host Station"):card.versus[i].first;
            if(!name.empty())name[0]=static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
            const std::string label="VS "+name;
            smallCaption(*db_session,label,x,top,width-6,true);
            blocks(surface,x,top+l.detailLine,width-10,barH,card.versus[i].second);
        }
        y+=vsRows*vsStep;
    }
    if(!card.description.empty()&&y+3*l.detailLine<=l.bottom)
    {
        y+=l.detailLine/2;
        fill(surface,l.right,y-3,l.width,1,edge);
        const auto lines=wrapCaption(*db_session,"Description\n"+card.description,l.width-8,(l.bottom-y)/l.detailLine);
        for(size_t i=0;i<lines.size();++i)
            smallCaption(*db_session,lines[i],l.right+4,y+(int)i*l.detailLine,l.width-8);
    }
    if(!wires.empty())
    {
        const int top=l.previewTop+modelHeight;
        fill(surface,l.right+1,top,l.previewWidth-2,2*l.detailLine-1,body);
        sklt_wis wire{};
        const int width=l.previewWidth/wires.size();
        for(size_t i=0;i<wires.size();++i)
        {
            const float x=2.0f*(l.right+(i+0.5f)*width)/p_YW->_screenSize.x-1;
            const float wy=2.0f*(top+l.detailLine)/p_YW->_screenSize.y-1;
            yw_RenderInfoWeaponLikeWire(p_YW,&wire,wires[i],nullptr,x,wy);
        }
    }
    auto *listFont=GFX::Engine.GetTileset(18);
    const int barHeight=listFont?listFont->h:l.line-2;
    const Uint32 trunkColor=SDL_MapSurfaceRGB(surface,118,193,198);
    const int glowT=(int)(GlobalTime%1200),glowPulse=(glowT<600?glowT:1200-glowT)*255/600;
    if(workshop)
    {
        // List decoration: blue group titles, and an arrow from each Host Station to every gun mounted on it.
        const auto &list=db_session->workshopRows;
        const int count=std::min(l.rows,(int)list.size()-db_page*l.rows);
        // Where each gun name really starts: the first light text pixel on the button already drawn.
        // Read before anything is painted over the list, so it follows whatever font the buttons use.
        std::vector<int> starts(std::max(0,count),l.listWidth/2);
        for(int row=0;row<count;++row)
        {
            if(list[db_page*l.rows+row].parent<0)continue;
            const int top=l.listTop+row*l.line;
            for(int x=4;x<l.listWidth;++x)
            {
                bool text=false;
                for(int y=top+barHeight/4;y<top+barHeight*3/4&&!text;++y)
                {
                    Uint8 r,g,b,a;
                    text=SDL_ReadSurfacePixel(surface,x,y,&r,&g,&b,&a)&&(r+g+b)/3>150;
                }
                if(text){starts[row]=x;break;}
            }
        }
        auto nameStart=[&](int row){return starts[row];};
        for(int row=0;row<count;++row)
        {
            const auto &r=list[db_page*l.rows+row];
            const int top=l.listTop+row*l.line;
            if(r.header){tintBlue(surface,0,top,l.listWidth,barHeight);continue;}
            if(r.parent<0||(row>0&&list[db_page*l.rows+row-1].parent>=0))continue;
            // First gun of a run: the trunk starts at a fixed left margin so it never shifts on selection.
            int last=row;
            while(last+1<count&&list[db_page*l.rows+last+1].parent>=0)++last;
            const int x=6;
            const int from=row>0?l.listTop+(row-1)*l.line+barHeight:l.listTop;
            const int to=l.listTop+last*l.line+barHeight/2;
            fill(surface,x,from,2,to-from+2,trunkColor);
            for(int g=row;g<=last;++g)
            {
                const int y=l.listTop+g*l.line+barHeight/2,tip=std::max(x+6,nameStart(g)-4);
                fill(surface,x,y,tip-x,2,trunkColor);
                arrowHead(surface,tip,y,5,trunkColor);
            }
        }
        p_YW->RenderPlasmaCurrencyBank();
        // Special glowing style for the active Equip / Purchase action button above the list.
        const int pIdx=database_button?database_button->GetIndexByID(UIWidgets::DB_BTN_PURCHASE):-1;
        if(pIdx>=0&&(database_button->field_d8[pIdx].flags&NC_STACK_button::FLAG_DRAW))
        {
            const auto &pb=database_button->field_d8[pIdx];
            const bool active=!(pb.flags&NC_STACK_button::FLAG_DISABLED);
            const bool isEquip=pb.caption=="Equip";
            const bool isPurchase=pb.caption.find("Purchase ")==0;
            if((active&&isEquip)||isPurchase)
            {
                if(isPurchase)fill(surface,pb.xpos,pb.ypos,pb.width,barHeight,SDL_MapSurfaceRGB(surface,40,90,105));
                glowBar(surface,pb.xpos,pb.ypos,pb.width,barHeight,isEquip,glowPulse);
                if(isPurchase)
                {
                    const int size=std::max(1,std::min(barHeight-2,l.detailLine-2));
                    const int textWidth=std::min(smallWidth(*db_session,pb.caption),pb.width-size-12);
                    const int left=pb.xpos+std::max(2,(pb.width-textWidth-size-3)/2);
                    fitCaption(*db_session,pb.caption,left,pb.ypos,textWidth,barHeight);
                    if(auto *icon=StatusIconLoad(StatusIconPlasmaPath(p_YW),size,size))
                        StatusIconRenderBitmap(p_YW,icon,left+textWidth+3,pb.ypos+(barHeight-size)/2,size);
                }
            }
        }
        const int equipped=p_YW->GetWorkshopHost();
        const auto &vehicles=db_session->definitions->GetVhclProtos();
        const std::string active=equipped>=0&&equipped<(int)vehicles.size()?vehicles[equipped].name:"Mission default";
        // Under the page label, centered and on a transparent background: the equipped Host Station,
        // shown whenever the Equip/Purchase button is not occupying that spot.
        const int actionIdx=database_button?database_button->GetIndexByID(UIWidgets::DB_BTN_PURCHASE):-1;
        const bool actionShown=actionIdx>=0&&(database_button->field_d8[actionIdx].flags&NC_STACK_button::FLAG_DRAW);
        if(!actionShown)
        {
            // Just the equipped name, preceded by its unit icon: no label, still centered on this line.
            // The icon comes from the database's TYPE_NS sheet, the same one used by the preview icon.
            const uint32_t icon=equipped>=0&&equipped<(int)vehicles.size()?vehicles[equipped].type_icon:0;
            TileMap *icons=db_session->icons&&db_session->icons->img&&icon?db_session->icons.get():nullptr;
            Common::PointRect glyph;
            if(icons)glyph=icons->Glyph(icon);
            if(glyph.w<=0||glyph.h<=0)icons=nullptr;
            const int iconH=icons?std::max(1,std::min(l.line-2,24)):0;
            const int iconW=icons?std::max(1,iconH*glyph.w/glyph.h):0;
            const int gap=icons?4:0;
            const int textW=smallWidth(*db_session,active);
            const int left=std::max(8,(l.listWidth-iconW-gap-textW)/2);
            if(icons)
            {
                SDL_Rect src{glyph.x,glyph.y,glyph.w,glyph.h};
                SDL_Rect dst{left,3*l.line+(l.line-iconH)/2,iconW,iconH};
                SDL_BlitSurfaceScaled(icons->Page(icon),&src,surface,&dst,SDL_SCALEMODE_NEAREST);
            }
            smallCaption(*db_session,active,left+iconW+gap,3*l.line+(l.line-l.detailLine)/2,
                         std::max(10,l.listWidth-left-iconW-gap-8),true);
        }
        if(db_session->HasMessage(GlobalTime))
        {
            // Centered in the header of the right pane (name on the left, Plasma bank on the right); gone after 5 seconds.
            const int w=smallWidth(*db_session,db_session->transactionMessage);
            smallCaption(*db_session,db_session->transactionMessage,std::max(l.right+l.width/4,l.right+(l.width-w)/2),2*l.line+2,w+4,true);
        }
    }
    // Selected list item marker: classic "<" text character on the right side of the row (Database & Workshop).
    if(db_entry_id>=0&&db_selected>=0&&db_selected<l.rows)
    {
        // The selected row glows, so it is clear which entry is open.
        glowBar(surface,0,l.listTop+db_selected*l.line,l.listWidth,barHeight,false,glowPulse);
        CmdStream out;
        FontUA::select_tileset(&out,18);
        FontUA::set_center_xpos(&out,l.listWidth-22-(p_YW->_screenSize.x/2));
        FontUA::set_center_ypos(&out,l.listTop+db_selected*l.line-(p_YW->_screenSize.y/2));
        FontUA::copy_position(&out);
        FontUA::set_txtColor(&out,p_YW->_iniColors[68].r,p_YW->_iniColors[68].g,p_YW->_iniColors[68].b);
        FontUA::add_txt(&out,14,2,"<");
        FontUA::set_end(&out);
        GFX::Engine.ProcessDrawSeq(out);
    }
    SFXEngine::SFXe.UpdateSoundCarrier(&db_session->carrier);SDL_SetSurfaceClipRect(surface,&oldClip);
}
