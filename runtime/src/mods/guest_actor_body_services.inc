// Boss body services (mod_actor_body.h): freeze, hit-zone masks and the zone listeners of shared bodies. Included by
// guest_mods.cpp right after guest_actor_services.inc (it uses its handle bindings). All dispatch is on the game thread.
std::map<std::string,uint32_t> g_zone_listeners;  // module id -> its listener function
bool g_zone_sink_installed=false;
void zone_event(Cpu* cpu,uint32_t actor,const mod_actor::Hit& hit){
    std::string owner_mod;{mod_actor::Identity identity;if(mod_actor::identify(cpu,actor,identity))owner_mod=identity.mod;}
    const auto listeners=g_zone_listeners;  // a listener may register or replace one
    for(const auto& [module_id,callback]:listeners){
        if(module_id==owner_mod||!actor_owned_function(module_id,callback))continue;
        Loaded* module=nullptr;for(auto& loaded:g_loaded)if(loaded.id==module_id)module=&loaded;if(!module)continue;
        const uint32_t event=module->heap->allocate(48);if(!event)continue;
        std::memset(mem::ptr(event),0,48);st32(event,48);st32(event+4,1);st32(event+8,actor);st32(event+12,hit.zone);st32(event+16,hit.weapon);
        st32(event+20,hit.attack_type);st32(event+24,hit.flags);st32(event+28,hit.sequence);stf32(event+32,hit.position.x);stf32(event+36,hit.position.y);stf32(event+40,hit.position.z);
        const Cpu saved=*cpu;
        try{guest_call(cpu,callback,{event});}catch(...){LOG("[guestmod:%s] zone listener failed; removed",module_id.c_str());g_zone_listeners.erase(module_id);}
        *cpu=saved;module->heap->release(event);
    }
}
// wwhd_actor_zone_listen(fn): fn(event) for every zone hit on another mod's "shared" body; 0 removes it.
void svc_actor_zone_listen(Cpu* c){
    auto& mod=owner(c);const uint32_t callback=c->r[3];c->r[3]=0;
    if(!callback){g_zone_listeners.erase(mod.id);c->r[3]=1;return;}
    if(!actor_owned_function(mod.id,callback))return;
    g_zone_listeners[mod.id]=callback;
    if(!g_zone_sink_installed){mod_actor::set_zone_sink(zone_event);g_zone_sink_installed=true;}
    c->r[3]=1;
}
void svc_actor_freeze(Cpu* c){const float seconds=float(c->f[1].ps0);const auto id=actor_mutable(c);c->r[3]=id&&mod_actor::freeze(c,*id,seconds);}
void svc_actor_freeze_as(Cpu* c){
    auto& mod=owner(c);const float seconds=float(c->f[1].ps0),blend=float(c->f[2].ps0),tint=float(c->f[3].ps0);const uint32_t name=c->r[4];const auto id=actor_mutable(c);std::string clip;
    c->r[3]=id&&(!name||(mod_string(mod,name,32,clip)&&story_mail::valid_id(clip)))&&std::isfinite(blend)&&blend>=0&&blend<=2&&std::isfinite(tint)&&tint>=0&&tint<=5&&
        mod_actor::freeze_as(c,*id,seconds,{clip,blend*30,uint32_t(tint*30+.5f)});
}
void svc_actor_attack_zones(Cpu* c){const uint32_t mask=c->r[4],damage=c->r[5];const auto id=actor_mutable(c);c->r[3]=id&&mod_actor::attack_zones(c,*id,mask,damage);}
void svc_actor_attack_result(Cpu* c){auto& mod=owner(c);const uint32_t handle=c->r[3];c->r[3]=actor_binding(c,handle,mod.id)?mod_actor::attack_done(c,g_actor_identities.at(handle)):0;}
void svc_actor_frozen(Cpu* c){auto& mod=owner(c);const uint32_t handle=c->r[3];c->r[3]=actor_binding(c,handle,mod.id)?mod_actor::frozen_frames(c,g_actor_identities.at(handle)):0;}
void svc_actor_hit_zones(Cpu* c){const uint32_t mask=c->r[4];const auto id=actor_mutable(c);c->r[3]=id&&mod_actor::set_hit_zones(c,*id,mask);}
// wwhd_actor_freeze_shared(actor, seconds): a native actor address from a zone event; only "shared" bodies.
void svc_actor_freeze_shared(Cpu* c){const uint32_t actor=c->r[3];const float seconds=float(c->f[1].ps0);c->r[3]=!g_actor_draw_callback&&mod_actor::freeze_shared(c,actor,seconds);}
