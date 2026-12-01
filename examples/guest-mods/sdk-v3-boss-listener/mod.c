/* SPDX-License-Identifier: MPL-2.0
 * The cross-mod side of boss bodies: zone events of other mods' "shared" bodies. On a boomerang hit it freezes the
 * body for 3 s through wwhd_actor_freeze_shared (the owner's own on_hit runs after this and may freeze it longer). */
#include "wwhd_guest.h"
#include "wwhd/bindings.h"
static u32 listening;
static void zone_event(const wwhd_actor_zone_event_v1* e){
    if(e->size!=48||e->version!=1)return;
    wwhd_log_int("listener: zone event, zone",(s32)e->zone);wwhd_log_int("listener: weapon",(s32)e->weapon);wwhd_log_hex("listener: attack type",e->attack_type);
    if(e->weapon==WWHD_WEAPON_BOOMERANG&&!(e->flags&WWHD_HIT_FROZEN))wwhd_log(wwhd_actor_freeze_shared(e->actor,3.f)?"listener: froze the shared body for 3 s":"listener: shared freeze refused");
}
WWHD_HOOK(WWHD_ADDR_daPy_Execute,listener_start,(void* link)){
    (void)link;if(!listening&&wwhd_actor_zone_listen(zone_event)){listening=1;wwhd_log("listener: listening to shared boss bodies");}
}
