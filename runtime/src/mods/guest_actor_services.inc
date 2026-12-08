// Internal guest_mods.cpp implementation; Loaded/owner and bounded strings are
// defined by the including translation unit. All dispatch is on the game thread.
mod_actor::behavior::Registry g_actor_registry;
std::map<uint32_t,mod_actor::Identity> g_actor_identities;
thread_local bool g_actor_draw_callback=false;

bool actor_owned_function(const std::string& owner_id,uint32_t function){
    for(const auto& mod:g_loaded)if(mod.id==owner_id)
        for(uint32_t i=0;i<mod.m->func_count;++i)if(mod.m->funcs[i].addr==function)return true;
    return false;
}
void actor_sweep(Cpu* c){
    for(auto it=g_actor_identities.begin();it!=g_actor_identities.end();){
        if(!mod_actor::resolve(c,it->second)){g_actor_registry.invalidate(it->first);it=g_actor_identities.erase(it);}
        else ++it;
    }
}
std::optional<mod_actor::behavior::Binding> actor_binding(Cpu* c,uint32_t handle,const std::string& owner_id){
    const auto it=g_actor_identities.find(handle);if(it==g_actor_identities.end())return {};
    const auto identity=it->second;
    return g_actor_registry.resolve(handle,owner_id,[&](const auto& native){return native.process_id==identity.process_id&&native.declaration_token==identity.token&&identity.mod==owner_id&&mod_actor::resolve(c,identity)!=0;});
}
bool actor_buffer(Cpu* c,const Loaded& mod,uint32_t address,uint32_t bytes){
    if(!address||uint64_t(address)+bytes>0x100000000ull)return false;
    if(setting_buffer(mod,address,bytes))return true;
    for(const auto& [handle,identity]:g_actor_identities){
        if(identity.mod!=mod.id)continue;const auto binding=actor_binding(c,handle,mod.id);if(!binding)continue;
        const uint32_t begin=mod_actor::userdata_address(c,identity);
        if(begin&&address>=begin&&uint64_t(address)+bytes<=uint64_t(begin)+binding->userdata_size)return true;
    }
    return false;
}
bool actor_dispatch(Cpu* c,uint32_t handle,mod_actor::behavior::Event event,uint32_t argument=0){
    const auto it=g_actor_identities.find(handle);if(it==g_actor_identities.end())return false;
    const auto identity=it->second;
    const auto dispatch=g_actor_registry.begin_callback(handle,identity.mod,event,[&](const auto& native){return native.process_id==identity.process_id&&native.declaration_token==identity.token&&mod_actor::resolve(c,identity)!=0;},actor_owned_function);
    if(!dispatch)return actor_binding(c,handle,identity.mod).has_value(); // optional callback
    const uint32_t userdata=dispatch->binding.userdata_size?mod_actor::userdata_address(c,identity):0;
    if(dispatch->binding.userdata_size&&!userdata){g_actor_registry.finish_callback(dispatch->ticket,false);mod_actor::quarantine_combat(c,identity);return false;}
    const Cpu saved=*c;const bool prior_draw=g_actor_draw_callback;g_actor_draw_callback=prior_draw||event==mod_actor::behavior::Event::Draw;
    bool success=true;
    try{
        if(event==mod_actor::behavior::Event::Execute){c->f[1].ps0=1.0/30.0;guest_call(c,dispatch->function,{handle,userdata});}
        else if(event==mod_actor::behavior::Event::Create||event==mod_actor::behavior::Event::Talk||event==mod_actor::behavior::Event::Hit)guest_call(c,dispatch->function,{handle,userdata,argument});
        else guest_call(c,dispatch->function,{handle,userdata});
    }catch(...){success=false;LOG("[guestmod:%s] actor %s callback failed; registration quarantined",identity.mod.c_str(),identity.id.c_str());}
    *c=saved;g_actor_draw_callback=prior_draw;g_actor_registry.finish_callback(dispatch->ticket,success);if(!success)mod_actor::quarantine_combat(c,identity);
    return success&&actor_binding(c,handle,identity.mod).has_value();
}
void behavior_sink(Cpu* c,uint32_t actor,mod_actor::BehaviorEvent event,const mod_actor::Hit* hit){
    using Event=mod_actor::BehaviorEvent;using Callback=mod_actor::behavior::Event;
    if(!c)return;
    struct PreserveCpu {Cpu* cpu;Cpu saved;~PreserveCpu(){*cpu=saved;}} preserve{c,*c};
    if(event==Event::Destroy){
        const uint32_t process=ld32(actor+4);
        for(auto it=g_actor_identities.begin();it!=g_actor_identities.end();)if(it->second.process_id==process){g_actor_registry.invalidate(it->first);it=g_actor_identities.erase(it);}else ++it;
        return;
    }
    mod_actor::Identity identity;if(!mod_actor::identify(c,actor,identity))return;
    uint32_t handle=mod_actor::behavior_handle(c,identity);
    if(!actor_binding(c,handle,identity.mod)){
        actor_sweep(c);
        const auto reason=event==Event::CreateRestored?mod_actor::behavior::Creation::Restored:mod_actor::behavior::Creation::New;
        const auto binding=g_actor_registry.issue(identity.mod,identity.token,identity.process_id,reason);if(!binding)return;
        handle=binding->handle;g_actor_identities.emplace(handle,identity);
        if(!mod_actor::set_behavior_handle(c,identity,handle)){g_actor_registry.invalidate(handle);g_actor_identities.erase(handle);return;}
        const uint32_t userdata=mod_actor::userdata_address(c,identity);
        if(binding->userdata_size&&!userdata){g_actor_registry.quarantine_registration(identity.mod,identity.token);return;}
        if(binding->initialize_userdata()&&binding->userdata_size)std::memset(mem::ptr(userdata),0,binding->userdata_size);
        if(!actor_dispatch(c,handle,Callback::Create,uint32_t(reason)))return;
    }
    if(event==Event::CreateNew||event==Event::CreateRestored)return;
    if(event==Event::Execute){actor_dispatch(c,handle,Callback::Execute);return;}
    if(event==Event::Posed){actor_dispatch(c,handle,Callback::Posed);return;}
    if(event==Event::Draw){actor_dispatch(c,handle,Callback::Draw);return;}
    if(event==Event::TalkBegin||event==Event::TalkEnd||event==Event::TalkCancel){actor_dispatch(c,handle,Callback::Talk,event==Event::TalkBegin?0:event==Event::TalkEnd?1:2);return;}
    if(event!=Event::Hit||!hit)return;
    const uint32_t packet=mod_actor::hit_event_address(c,identity);if(!packet)return;
    uint32_t source_handle=0;
    if(hit->source_kind==2)for(const auto& [candidate,source]:g_actor_identities)if(source.mod==identity.mod&&source.process_id==hit->source_process_id&&actor_binding(c,candidate,identity.mod)){source_handle=candidate;break;}
    std::memset(mem::ptr(packet),0,64);st32(packet,64);st32(packet+4,1);st32(packet+8,hit->sequence);st32(packet+12,hit->attack_type);st32(packet+16,hit->attack_power);st32(packet+20,hit->source_kind);st32(packet+24,source_handle);st32(packet+52,hit->zone);st32(packet+56,hit->zone?hit->weapon:uint32_t(mod_actor_body::weapon(hit->attack_type)));st32(packet+60,hit->zone?hit->flags:mod_actor_body::hit_flags(hit->attack_type,false,hit->source_kind==1));
    const float values[]={hit->position.x,hit->position.y,hit->position.z,hit->reaction.x,hit->reaction.y,hit->reaction.z};
    for(unsigned i=0;i<6;++i){if(!std::isfinite(values[i]))return;stf32(packet+28+i*4,values[i]);}
    actor_dispatch(c,handle,Callback::Hit,packet);
}
void svc_actor_register(Cpu* c){
    auto& mod=owner(c);std::string id;const uint32_t pointer=c->r[4];c->r[3]=mod_string(mod,c->r[3],32,id)?1:0;
    if(!c->r[3]||!story_mail::valid_id(id)||!setting_buffer(mod,pointer,32)||pointer%4){c->r[3]=0;return;}
    const uint32_t token=mod_actor::declaration_token(mod.id,id);mod_actor::behavior::Table table;
    table.size=ld32(pointer);table.version=ld32(pointer+4);table.userdata_size=ld32(pointer+8);table.create=ld32(pointer+12);table.execute=ld32(pointer+16);table.draw=ld32(pointer+20);table.talk=ld32(pointer+24);table.on_hit=ld32(pointer+28);
    if(table.size==mod_actor::behavior::TableBytes2){if(!setting_buffer(mod,pointer,table.size)){c->r[3]=0;return;}table.posed=ld32(pointer+32);}
    c->r[3]=g_actor_registry.register_behavior(mod.id,token,table,actor_owned_function);
    if(c->r[3]&&table.posed&&!mod_actor::set_pose_notifications(mod.id,id,true)){g_actor_registry.quarantine_registration(mod.id,token);c->r[3]=0;return;}
    if(c->r[3]&&table.on_hit&&!mod_actor::set_hit_notifications(mod.id,id,true)){g_actor_registry.quarantine_registration(mod.id,token);c->r[3]=0;}
}
void svc_actor_find(Cpu* c){
    auto& mod=owner(c);std::string id;const bool valid=mod_string(mod,c->r[3],32,id)&&story_mail::valid_id(id);c->r[3]=0;if(!valid)return;
    for(const auto& [handle,identity]:g_actor_identities)if(identity.mod==mod.id&&identity.id==id&&actor_binding(c,handle,mod.id)){c->r[3]=handle;return;}
}
void svc_actor_userdata(Cpu* c){auto& mod=owner(c);const uint32_t handle=c->r[3];const auto binding=actor_binding(c,handle,mod.id);c->r[3]=binding&&binding->userdata_size?mod_actor::userdata_address(c,g_actor_identities.at(handle)):0;}
void svc_actor_get(Cpu* c){
    auto& mod=owner(c);const uint32_t handle=c->r[3],out=c->r[4];c->r[3]=0;
    if(!actor_binding(c,handle,mod.id)||!actor_buffer(c,mod,out,80)||ld32(out)!=80||ld32(out+4)!=1)return;
    mod_actor::State state;if(!mod_actor::snapshot(c,g_actor_identities.at(handle),state))return;
    const float values[]={state.position.x,state.position.y,state.position.z,state.rotation.x,state.rotation.y,state.rotation.z,state.collision_radius,state.collision_height};
    for(unsigned i=0;i<8;++i)stf32(out+8+i*4,values[i]);
    st32(out+40,(state.collision_enabled?1u:0u)|(state.pushable?2u:0u)|(state.scene_owned?4u:0u)|(state.frozen?8u:0u));std::memset(mem::ptr(out+44),0,36);std::memcpy(mem::ptr(out+44),state.animation.data(),std::min(size_t(32),state.animation.size()));c->r[3]=1;
}
std::optional<mod_actor::Identity> actor_mutable(Cpu* c){auto& mod=owner(c);const uint32_t handle=c->r[3];if(g_actor_draw_callback||!actor_binding(c,handle,mod.id))return {};return g_actor_identities.at(handle);}
void svc_actor_combat_get(Cpu* c){
    auto& mod=owner(c);const uint32_t handle=c->r[3],out=c->r[4];c->r[3]=0;
    if(!actor_binding(c,handle,mod.id)||!actor_buffer(c,mod,out,64)||ld32(out)!=64||ld32(out+4)!=1)return;
    mod_actor::CombatState state;if(!mod_actor::combat_snapshot(c,g_actor_identities.at(handle),state))return;
    const uint32_t values[]={state.health,state.max_health,state.phase,state.flags,state.last_damage_sequence,state.reward_status,state.native_drop_status,state.invulnerability_frames,state.reaction_frames,state.attack_active_frames,state.attack_cooldown_frames};
    for(unsigned i=0;i<11;++i)st32(out+8+i*4,values[i]);for(unsigned i=0;i<3;++i)st32(out+52+i*4,0);c->r[3]=1;
}
void svc_actor_attack_begin(Cpu* c){const auto id=actor_mutable(c);c->r[3]=id&&mod_actor::attack_begin(c,*id);}
void svc_actor_attack_cancel(Cpu* c){const auto id=actor_mutable(c);c->r[3]=id&&mod_actor::attack_cancel(c,*id);}
void svc_actor_set_position(Cpu* c){const auto id=actor_mutable(c);c->r[3]=id&&mod_actor::set_position(c,*id,{float(c->f[1].ps0),float(c->f[2].ps0),float(c->f[3].ps0)});}
void svc_actor_set_rotation(Cpu* c){const auto id=actor_mutable(c);c->r[3]=id&&mod_actor::set_rotation(c,*id,{float(c->f[1].ps0),float(c->f[2].ps0),float(c->f[3].ps0)});}
void svc_actor_set_scale(Cpu* c){const auto id=actor_mutable(c);c->r[3]=id&&mod_actor::set_scale(c,*id,{float(c->f[1].ps0),float(c->f[2].ps0),float(c->f[3].ps0)});}
void svc_actor_camera_frame(Cpu* c){
    auto& mod=owner(c);const uint32_t name=c->r[4],flags=c->r[5];const auto id=actor_mutable(c);std::string type;
    c->r[3]=id&&!(flags&~1u)&&(!name||mod_string(mod,name,24,type))&&mod_actor::camera_frame(c,*id,type,{float(c->f[1].ps0),float(c->f[2].ps0),float(c->f[3].ps0)},flags&1);
}
void svc_actor_set_collision(Cpu* c){const uint32_t flags=c->r[4];const auto id=actor_mutable(c);c->r[3]=id&&!(flags&~3u)&&mod_actor::set_collision(c,*id,float(c->f[1].ps0),float(c->f[2].ps0),flags&1,flags&2);}
void svc_actor_set_animation(Cpu* c){
    auto& mod=owner(c);const auto id=actor_mutable(c);std::string clip;const float blend=float(c->f[1].ps0);const uint32_t loop=c->r[5];
    c->r[3]=id&&loop<=1&&std::isfinite(blend)&&blend>=0&&blend<=2&&mod_string(mod,c->r[4],32,clip)&&story_mail::valid_id(clip)&&mod_actor::set_animation(c,*id,clip,blend*30,loop);
}
void svc_actor_play(Cpu* c){
    auto& mod=owner(c);const auto id=actor_mutable(c);std::string clip;const uint32_t name=c->r[4],flags=c->r[5];
    const float blend=float(c->f[1].ps0),speed=float(c->f[2].ps0),start=float(c->f[3].ps0);
    c->r[3]=id&&!(flags&~3u)&&std::isfinite(blend)&&blend>=0&&blend<=2&&mod_string(mod,name,32,clip)&&story_mail::valid_id(clip)&&
        mod_actor::play_clip(c,*id,clip,{blend*30,speed,start,(flags&1)!=0,(flags&2)!=0});
}
void svc_actor_play_speed(Cpu* c){const float speed=float(c->f[1].ps0);const auto id=actor_mutable(c);c->r[3]=id&&mod_actor::clip_speed(c,*id,speed);}
void svc_actor_clip_get(Cpu* c){
    auto& mod=owner(c);const uint32_t handle=c->r[3],out=c->r[4];c->r[3]=0;mod_actor::ClipState state;
    if(!actor_binding(c,handle,mod.id)||!actor_buffer(c,mod,out,64)||ld32(out)!=64||ld32(out+4)!=1||!mod_actor::clip_state(c,g_actor_identities.at(handle),state))return;
    stf32(out+8,state.frame);stf32(out+12,state.end);stf32(out+16,state.speed);st32(out+20,(state.loop?1u:0u)|(state.ended?2u:0u)|(state.blending?4u:0u));
    std::memset(mem::ptr(out+24),0,40);std::memcpy(mem::ptr(out+24),state.clip.data(),std::min(size_t(32),state.clip.size()));c->r[3]=1;
}
void svc_actor_clip_passed(Cpu* c){auto& mod=owner(c);const uint32_t handle=c->r[3];const float frame=float(c->f[1].ps0);c->r[3]=actor_binding(c,handle,mod.id)&&mod_actor::clip_passed(c,g_actor_identities.at(handle),frame);}
void svc_actor_bone(Cpu* c){auto& mod=owner(c);const uint32_t handle=c->r[3];std::string name;const bool ok=mod_string(mod,c->r[4],32,name);c->r[3]=ok&&actor_binding(c,handle,mod.id)?mod_actor::bone_index(c,g_actor_identities.at(handle),name):0;}
void svc_actor_pose(Cpu* c){
    auto& mod=owner(c);const uint32_t at=c->r[4],count=c->r[5];const auto id=actor_mutable(c);c->r[3]=0;
    if(!id||!count||count>mod_actor::kMaxBones||at%4||!actor_buffer(c,mod,at,count*44))return;
    std::vector<std::pair<unsigned,mod_actor::pose::Bone>> bones;bones.reserve(count);
    for(uint32_t n=0;n<count;++n){const uint32_t p=at+n*44;if(!ld32(p))return;mod_actor::pose::Bone b;b.flags=ld32(p+4);b.weight=ldf32(p+8);for(unsigned k=0;k<4;++k)b.rotation[k]=ldf32(p+12+4*k);for(unsigned k=0;k<3;++k)b.translation[k]=ldf32(p+28+4*k);b.scale=ldf32(p+40);bones.emplace_back(ld32(p)-1,b);}
    c->r[3]=mod_actor::set_pose(c,*id,bones);
}
void svc_actor_pose_clear(Cpu* c){const auto id=actor_mutable(c);c->r[3]=id&&mod_actor::clear_pose(c,*id);}
// a data searchlight's state (wwhd_searchlight_state): read-only
void svc_searchlight_state(Cpu* c){
    auto& mod=owner(c);const uint32_t handle=c->r[3],out=c->r[4];c->r[3]=0;
    if(!actor_binding(c,handle,mod.id)||!actor_buffer(c,mod,out,32)||ld32(out)!=32||ld32(out+4)!=1)return;
    const auto& id=g_actor_identities.at(handle);story_actors::SearchlightState st;
    if(!story_actors::searchlight_state(id.mod,id.id,st))return;
    for(unsigned k=0;k<3;++k)stf32(out+8+k*4,st.spot[k]);
    st32(out+20,uint32_t(st.mode));stf32(out+24,st.light);st32(out+28,st.eye_inside?1u:0u);c->r[3]=1;
}
void svc_actor_bone_matrix(Cpu* c){
    auto& mod=owner(c);const uint32_t handle=c->r[3],bone=c->r[4],out=c->r[5];c->r[3]=0;std::array<float,12> m;
    if(!bone||out%4||!actor_binding(c,handle,mod.id)||!actor_buffer(c,mod,out,48)||!mod_actor::bone_matrix(c,g_actor_identities.at(handle),bone-1,m))return;
    for(unsigned k=0;k<12;++k)stf32(out+4*k,m[k]);c->r[3]=1;
}
bool actor_material(Cpu* c,std::optional<mod_actor::Identity>& id,std::string& material){auto& mod=owner(c);const uint32_t name=c->r[4];id=actor_mutable(c);return id&&mod_string(mod,name,64,material)&&!material.empty();}
void svc_actor_material_color(Cpu* c){std::optional<mod_actor::Identity> id;std::string m;const float r=float(c->f[1].ps0),g=float(c->f[2].ps0),b=float(c->f[3].ps0);c->r[3]=actor_material(c,id,m)&&mod_actor::material_colour(c,*id,m,r,g,b);}
void svc_actor_material_glow(Cpu* c){std::optional<mod_actor::Identity> id;std::string m;const float glow=float(c->f[1].ps0);c->r[3]=actor_material(c,id,m)&&mod_actor::material_glow(c,*id,m,glow);}
void svc_actor_material_show(Cpu* c){std::optional<mod_actor::Identity> id;std::string m;const uint32_t shown=c->r[5];c->r[3]=shown<=1&&actor_material(c,id,m)&&mod_actor::material_show(c,*id,m,shown);}
void svc_actor_material_texture(Cpu* c){std::optional<mod_actor::Identity> id;std::string m,texture;const uint32_t name=c->r[5];auto& mod=owner(c);c->r[3]=actor_material(c,id,m)&&(!name||mod_string(mod,name,24,texture))&&mod_actor::material_texture(c,*id,m,texture);}
void svc_actor_walk(Cpu* c){
    auto& mod=owner(c);const auto id=actor_mutable(c);const uint32_t points=c->r[4],count=c->r[5],loop=c->r[6];const float speed=float(c->f[1].ps0);c->r[3]=0;
    if(!id||count<2||count>16||loop>1||!actor_buffer(c,mod,points,count*12))return;
    std::vector<story_notebook::WorldPoint> path;for(unsigned i=0;i<count;++i)path.push_back({u32_as_f32(ld32(points+i*12)),u32_as_f32(ld32(points+i*12+4)),u32_as_f32(ld32(points+i*12+8))});c->r[3]=mod_actor::start_path(c,*id,path,speed,loop);
}
void svc_actor_walk_quest(Cpu* c){
    auto& mod=owner(c);const auto id=actor_mutable(c);std::string quest;const float speed=float(c->f[1].ps0);float x=0,z=0;mod_actor::State state;
    c->r[3]=id&&mod_string(mod,c->r[4],32,quest)&&story_mail::valid_id(quest)&&story_notebook::place_position(mod.id,quest,x,z)&&mod_actor::snapshot(c,*id,state)&&std::hypot(double(x)-state.position.x,double(z)-state.position.z)<=10000&&mod_actor::start_path(c,*id,{state.position,{x,state.position.y,z}},speed,false);
}
void svc_actor_stop(Cpu* c){const auto id=actor_mutable(c);c->r[3]=id&&mod_actor::stop_path(c,*id);}
// Particle requests are one-shot and bounded per logic step. The native bank
// remains authoritative: an admitted name can still be unavailable here.
bool particle_budget(){
    static thread_local uint64_t last_step=0;
    static thread_local unsigned attempts=0;
    const uint64_t step=g_logic_step.load(std::memory_order_relaxed);
    if(!step)return false;
    if(step!=last_step){last_step=step;attempts=0;}
    if(attempts>=4)return false;
    ++attempts;return true;
}
int particle_room(Cpu* c){
    const Cpu saved=*c;uint32_t play=0;
    try{play=guest_call(c,GC(0x025200D4),{});}catch(...){*c=saved;return -1;}
    *c=saved;
    if(play<mem::kMem2Start||uint64_t(play)+0x5B38>mem::kMem2End)return -1;
    const uint32_t link=ld32(play+GI(0x5B34));
    if((link&3)||link<mem::kMem2Start||uint64_t(link)+0x327>mem::kMem2End||
       ld16(link+0xE)!=0x00A8||!ld32(link+4)||ld32(link+4)==0xFFFFFFFFu)return -1;
    const int room=int8_t(ld8(link+0x326));return room>=0&&room<=63?room:-1;
}
void svc_actor_particle(Cpu* c){
    const Cpu caller=*c;
    auto& mod=owner(c);const uint32_t handle=c->r[3],name_ptr=c->r[4],alpha=c->r[5];
    const float scale=float(c->f[1].ps0);std::string name;mod_actor::State state;
    const auto binding=actor_binding(c,handle,mod.id);
    const bool valid=!g_actor_draw_callback&&binding&&mod_string(mod,name_ptr,32,name)&&
        mod_actor::snapshot(c,g_actor_identities.at(handle),state);
    *c=caller;c->r[3]=0;if(!valid)return;
    const int room=particle_room(c);
    const uint32_t actor=mod_actor::resolve(c,g_actor_identities.at(handle));
    if(room<0||!actor||actor<mem::kMem2Start||uint64_t(actor)+0x327>mem::kMem2End||ld8(actor+0x326)!=unsigned(room)||!particle_budget())return;
    *c=caller;
    c->r[3]=story_particles::burst_named(c,name,
        {{state.position.x,state.position.y,state.position.z},room},{scale,alpha});
}
// wwhd_search_find (search_find.h): the lamp's handle in r3, the lens in f1..f3, the stage in r4, room r5, point r6
void svc_search_find(Cpu* c){
    const Cpu caller=*c;
    auto& mod=owner(c);const uint32_t handle=c->r[3],stage_ptr=c->r[4],room=c->r[5],point=c->r[6];
    const float lens[3]={float(c->f[1].ps0),float(c->f[2].ps0),float(c->f[3].ps0)};
    std::string stage;
    const auto binding=actor_binding(c,handle,mod.id);
    const bool valid=!g_actor_draw_callback&&binding&&mod_string(mod,stage_ptr,40,stage)&&room<64&&point<256&&
        std::isfinite(lens[0])&&std::isfinite(lens[1])&&std::isfinite(lens[2]);
    *c=caller;c->r[3]=0;
    if(!valid){LOG("[search_find] %s: refused (not one of the mod's actors, or a bad stage, room or point)",mod.id.c_str());return;}
    const uint32_t lamp=mod_actor::resolve(c,g_actor_identities.at(handle));
    *c=caller;c->r[3]=0;
    if(!lamp){LOG("[search_find] %s: the lamp is not in the world",mod.id.c_str());return;}
    // "stage:<id>": one of this mod's own stages (by its game name); anything else a game stage
    std::string name=stage;
    if(stage.rfind("stage:",0)==0){name=mod_stages::resolve(stage.find('/')==std::string::npos?"stage:"+mod.id+"/"+stage.substr(6):stage);
        if(name.empty()){LOG("[search_find] %s: no built stage %s",mod.id.c_str(),stage.c_str());return;}}
    if(name.empty()||name.size()>7){LOG("[search_find] %s: \"%s\" is not a stage",mod.id.c_str(),stage.c_str());return;}
    search_find::Request r;r.lamp=lamp;r.pid=ld32(lamp+4);r.lens[0]=lens[0];r.lens[1]=lens[1];r.lens[2]=lens[2];r.stage=name;r.room=room;r.point=point;
    std::string why;
    if(!search_find::start(c,r,why)){*c=caller;c->r[3]=0;LOG("[search_find] %s: refused: %s",mod.id.c_str(),why.c_str());return;}
    *c=caller;c->r[3]=1;
}
void svc_particle_at(Cpu* c){
    const Cpu caller=*c;
    auto& mod=owner(c);const uint32_t name_ptr=c->r[3],alpha=c->r[4];
    const story_particles::Position position{float(c->f[1].ps0),float(c->f[2].ps0),float(c->f[3].ps0)};
    const float scale=float(c->f[4].ps0);std::string name;
    const bool valid=!g_actor_draw_callback&&mod_string(mod,name_ptr,32,name);
    *c=caller;c->r[3]=0;if(!valid)return;
    const int room=particle_room(c);if(room<0||!particle_budget())return;
    *c=caller;
    c->r[3]=story_particles::burst_named(c,name,{position,room},{scale,alpha});
}
// wwhd_actor_texture_bind(actor, texture_id): one of this mod's declared "actor_textures" on one admitted live
// native instance, in its create window (guest_actor_textures.h has the rules and results).
void svc_actor_texture_bind(Cpu* c){
    const Cpu caller=*c;
    auto& mod=owner(c);const uint32_t actor=c->r[3],name_ptr=c->r[4];std::string id;
    int32_t result=guest_actor_textures::kUnknownTexture;
    if(g_actor_draw_callback)result=guest_actor_textures::kOutsideWindow;
    else if(!mod_string(mod,name_ptr,guest_actor_textures::kMaxId,id)||!guest_actor_textures::texture_id_ok(id))result=guest_actor_textures::kUnknownTexture;
    else if(!native_texture_refresh::installed())result=guest_actor_textures::kTextureUnavailable;
    else result=guest_actor_textures::bind(c,mod.id,actor,id);
    *c=caller;c->r[3]=uint32_t(result);
}
// wwhd_scene_play(id): one of the calling mod's data scenes, queued as an event is (story_scenes::request)
void svc_scene_play(Cpu* c){
    auto& mod=owner(c);std::string id;const uint32_t name=c->r[3];c->r[3]=0;
    if(!mod_string(mod,name,64,id)||id.empty())return;
    const bool queued=story_scenes::request(mod.id,id);
    LOG("[guestmod:%s] wwhd_scene_play %s: %s",mod.id.c_str(),id.c_str(),queued?"queued":"refused (unknown scene, full queue or a state loading)");
    c->r[3]=queued?1u:0u;
}
// wwhd_scene_playing(id or NULL)
void svc_scene_playing(Cpu* c){
    auto& mod=owner(c);std::string id;const uint32_t name=c->r[3];c->r[3]=0;
    if(name&&(!mod_string(mod,name,64,id)||id.empty()))return;
    c->r[3]=story_scenes::playing(mod.id,id)?1u:0u;
}
void svc_scene_music_register(Cpu* c){
    auto& mod=owner(c);const uint32_t callback=c->r[3];c->r[3]=0;if(!callback||!actor_owned_function(mod.id,callback)||g_actor_registry.in_flight())return;
    const std::string owner_id=mod.id;
    c->r[3]=story_scenes::register_music_hook(owner_id,[owner_id,callback](Cpu* cpu,const std::string& cue,story_scenes::MusicPhase phase,unsigned fade,story_scenes::StopReason reason){
        Loaded* module=nullptr;for(auto& loaded:g_loaded)if(loaded.id==owner_id)module=&loaded;
        if(!cpu||!module||!actor_owned_function(owner_id,callback)||!story_mail::valid_id(cue))return false;
        const uint32_t text=module->heap->allocate(uint32_t(cue.size()+1));if(!text)return false;
        std::memcpy(mem::ptr(text),cue.c_str(),cue.size()+1);const Cpu saved=*cpu;bool success=false;
        try{success=guest_call(cpu,callback,{text,uint32_t(phase),fade,uint32_t(reason)})!=0;}catch(...){LOG("[guestmod:%s] scene music callback failed",owner_id.c_str());}
        *cpu=saved;module->heap->release(text);return success;
    });
}
