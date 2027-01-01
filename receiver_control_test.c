/* Receiver callback regression tests with fake BTstack boundaries and real PCM
 * mixing. No native transport, controller, audio device or pairing DB is opened. */
#ifndef RECEIVER_IMPLEMENTATION
#define RECEIVER_IMPLEMENTATION "receiver.c"
#endif
#include "bluetooth_name.h"
#include RECEIVER_IMPLEMENTATION
#include <assert.h>
#include <math.h>

static btstack_packet_handler_t audio_handler,control_handler,volume_handler;
static avdtp_stream_endpoint_t fake_endpoint;
static unsigned supported_events,notified_volume;
static uint16_t disconnected_control;
uint8_t avrcp_disconnect(uint16_t cid) { disconnected_control=cid;return 0; }
void pair_store_allow_pairing(int enabled) { (void)enabled; }
int pair_store_has_key(const bd_addr_t addr) { (void)addr;return 0; }
static char advertised_name[65],service_name[65];
static uint8_t advertised_inquiry[240];

/* Fake only the protocol/library boundaries, retaining real event layouts from
 * the vendored headers. These stubs cannot touch Bluetooth or persistent data. */
void l2cap_init(void) {}
void sdp_init(void) {}
void a2dp_sink_init(void) {}
void avrcp_init(void) {}
void avrcp_controller_init(void) {}
void avrcp_target_init(void) {}
void a2dp_sink_register_packet_handler(btstack_packet_handler_t cb) {audio_handler=cb;}
void avrcp_register_packet_handler(btstack_packet_handler_t cb) {control_handler=cb;}
void avrcp_target_register_packet_handler(btstack_packet_handler_t cb) {volume_handler=cb;}
void avrcp_controller_register_packet_handler(btstack_packet_handler_t cb) {(void)cb;}
void a2dp_sink_register_media_handler(void (*cb)(uint8_t,uint8_t *,uint16_t)) {(void)cb;}
avdtp_stream_endpoint_t *a2dp_sink_create_stream_endpoint(avdtp_media_type_t media_type,
    avdtp_media_codec_type_t codec_type,const uint8_t *caps,uint16_t caps_size,
    uint8_t *configuration,uint16_t configuration_size) {
    (void)media_type;(void)codec_type;(void)caps;(void)caps_size;
    (void)configuration;(void)configuration_size;return &fake_endpoint;
}
uint8_t avdtp_local_seid(const avdtp_stream_endpoint_t *e) {(void)e;return 1;}
void a2dp_sink_disconnect(uint16_t cid) {(void)cid;}
const btstack_sbc_decoder_t *btstack_sbc_decoder_bluedroid_init_instance(btstack_sbc_decoder_bluedroid_t *ctx) {
    (void)ctx;assert(!"codec configuration is outside this callback test");return NULL;
}
void a2dp_sink_create_sdp_record(uint8_t *s,uint32_t h,uint16_t f,const char *n,const char *p) {
    (void)s;(void)h;(void)f;(void)p;strcpy(service_name,n);
}
void avrcp_controller_create_sdp_record(uint8_t *s,uint32_t h,uint16_t f,const char *n,const char *p) {
    (void)s;(void)h;(void)f;(void)n;(void)p;
}
void avrcp_target_create_sdp_record(uint8_t *s,uint32_t h,uint16_t f,const char *n,const char *p) {
    (void)s;(void)h;(void)n;(void)p;assert(f==AVRCP_FEATURE_MASK_CATEGORY_MONITOR_OR_AMPLIFIER);
}
uint32_t sdp_create_service_record_handle(void) {return 1;}
uint8_t sdp_register_service(const uint8_t *record) {(void)record;return 0;}
uint8_t avrcp_target_support_event(uint16_t cid,avrcp_notification_event_id_t event) {
    (void)cid;assert(event==AVRCP_NOTIFICATION_EVENT_VOLUME_CHANGED);supported_events++;return 0;
}
uint8_t avrcp_target_volume_changed(uint16_t cid,uint8_t volume) {(void)cid;notified_volume=volume;return 0;}
void gap_register_classic_connection_filter(int (*cb)(bd_addr_t,hci_link_type_t)) {(void)cb;}
void gap_set_local_name(const char *name) {strcpy(advertised_name,name);}
void gap_set_extended_inquiry_response(const uint8_t *data) {memcpy(advertised_inquiry,data,240);}
void gap_set_class_of_device(uint32_t value) {(void)value;}
void gap_set_default_link_policy_settings(uint16_t value) {(void)value;}
void gap_set_allow_role_switch(bool value) {(void)value;}
void gap_discoverable_control(uint8_t value) {(void)value;}
void gap_ssp_set_auto_accept(int value) {(void)value;}
void gap_ssp_set_io_capability(int value) {(void)value;}
int gap_ssp_confirmation_response(const bd_addr_t address) {(void)address;return 0;}
int gap_ssp_confirmation_negative(const bd_addr_t address) {(void)address;return 0;}
int gap_pin_code_negative(bd_addr_t address) {(void)address;return 0;}
uint8_t gap_disconnect(hci_con_handle_t handle) {(void)handle;return 0;}
void hci_connections_get_iterator(btstack_linked_list_iterator_t *it) {memset(it,0,sizeof(*it));}
bool btstack_linked_list_iterator_has_next(btstack_linked_list_iterator_t *it) {(void)it;return false;}
btstack_linked_item_t *btstack_linked_list_iterator_next(btstack_linked_list_iterator_t *it) {(void)it;return NULL;}
hci_connection_t *hci_connection_for_bd_addr_and_type(const bd_addr_t address,bd_addr_type_t type) {
    (void)address;(void)type;return NULL;
}
void hci_add_event_handler(btstack_packet_callback_registration_t *handler) {(void)handler;}
void btstack_run_loop_trigger_exit(void) {assert(!"unexpected receiver failure");}
size_t pair_store_trusted_count(void) {return 0;}
int pair_store_is_trusted(const bd_addr_t address) {(void)address;return 0;}
void pair_store_trust(const bd_addr_t address) {(void)address;}

static const bd_addr_t address={2,0,0,0,0,1};
static void audio_connected(uint16_t cid) {
    uint8_t packet[14]={HCI_EVENT_A2DP_META,12,A2DP_SUBEVENT_SIGNALING_CONNECTION_ESTABLISHED};
    little_endian_store_16(packet,3,cid);reverse_bd_addr(address,packet+5);
    audio_handler(HCI_EVENT_PACKET,0,packet,sizeof(packet));
}
static void control_connected(uint16_t cid) {
    uint8_t packet[14]={HCI_EVENT_AVRCP_META,12,AVRCP_SUBEVENT_CONNECTION_ESTABLISHED};
    little_endian_store_16(packet,4,cid);reverse_bd_addr(address,packet+6);
    control_handler(HCI_EVENT_PACKET,0,packet,sizeof(packet));
}
static void absolute_volume(uint16_t cid,uint8_t volume) {
    uint8_t packet[7]={HCI_EVENT_AVRCP_META,5,AVRCP_SUBEVENT_NOTIFICATION_VOLUME_CHANGED};
    little_endian_store_16(packet,3,cid);packet[5]=AVRCP_CTYPE_NOTIFY;packet[6]=volume;
    volume_handler(HCI_EVENT_PACKET,0,packet,sizeof(packet));
}
static void operation(uint16_t cid,uint8_t op,uint8_t pressed) {
    uint8_t packet[8]={HCI_EVENT_AVRCP_META,6,AVRCP_SUBEVENT_OPERATION};
    little_endian_store_16(packet,3,cid);packet[5]=op;packet[6]=pressed;
    volume_handler(HCI_EVENT_PACKET,0,packet,sizeof(packet));
}
static void released(int audio,uint16_t cid) {
    uint8_t packet[5]={0,3,0};
    packet[0]=audio?HCI_EVENT_A2DP_META:HCI_EVENT_AVRCP_META;
    packet[2]=audio?A2DP_SUBEVENT_SIGNALING_CONNECTION_RELEASED:AVRCP_SUBEVENT_CONNECTION_RELEASED;
    little_endian_store_16(packet,3,cid);
    (audio?audio_handler:control_handler)(HCI_EVENT_PACKET,0,packet,sizeof(packet));
}
static void attach_pcm(uint16_t cid) {
    assert(endpoints && !endpoints->source);
    endpoints->cid=cid;endpoints->source=mixer_source_create(cid,48000);
    assert(endpoints->source);mixer_source_playing(endpoints->source,1);
    sync_volume(peer_for_cid(cid));
}
static void expect_pcm(unsigned remote) {
    int16_t pcm_data[4000],output[960];
    for (unsigned i=0;i<4000;i++)pcm_data[i]=10000;
    mixer_flush();mixer_source_push(endpoints->source,pcm_data,2000,2);
    mixer_render(output,480);
    double expected=10000.0*remote/127;
    for (unsigned i=0;i<960;i++)assert(fabs(output[i]-expected)<1);
}
/* Validate the receiver/decoder contract without opening an audio device. */
static unsigned decoded;
static void verify_payload(void *context,uint8_t status,const uint8_t *data,uint16_t size) {
    (void)context;
    assert(!status && size==2 && data[0]==42 && data[1]==43);
    decoded++;
}
static void test_media(void) {
    static const btstack_sbc_decoder_t decoder={.decode_signed_16=verify_payload};
    endpoint *e=endpoints;
    e->codec=&decoder;e->playing=1;
    uint8_t frame[15]={0x80};
    frame[12]=1;frame[13]=42;frame[14]=43;
    media(e->seid,frame,sizeof(frame));
    assert(decoded==1);
    // A valid extension and padding must not change the decoded payload.
    uint8_t extended[25]={0xb0};
    extended[15]=1;extended[20]=1;extended[21]=42;extended[22]=43;extended[24]=2;
    media(e->seid,extended,sizeof(extended));
    assert(decoded==2);
    for (unsigned n=0;n<23;n++) media(e->seid,extended,(uint16_t)n);
    assert(decoded==2);
    uint8_t part[14]={0x80};
    part[12]=0xc0;part[13]=42;
    media(e->seid,part,sizeof(part));
    assert(e->fragment_size==1);
    part[3]=1;part[12]=0xa0;part[13]=43;
    media(e->seid,part,sizeof(part));
    assert(decoded==3 && !e->fragment_size);
    e->fragment_size=sizeof(e->fragment);e->fragment_sequence=0;
    media(e->seid,part,sizeof(part));
    assert(decoded==3 && !e->fragment_size);
    media(e->seid,frame,sizeof(frame));
    assert(decoded==4);
    e->playing=0;
    puts("PASS: media boundaries, extension, padding, fragments, clean recovery");
}
static void test_volume(void) {
    assert(receiver_init("synthetic speaker")==0);
    /* Reproduce AVRCP-before-A2DP: volume can arrive before audio exists. */
    control_connected(21);assert(peer_for_avrcp(21));
    assert(!peer_for_cid(0) && !peer_for_avrcp(0));
    assert(supported_events==1 && notified_volume==127);
    absolute_volume(21,64);assert(peer_for_avrcp(21)->remote==64);
    audio_connected(11);assert(peer_for_cid(11)==peer_for_avrcp(21));
    attach_pcm(11);test_media();expect_pcm(64);
    absolute_volume(21,0);expect_pcm(0);
    absolute_volume(21,127);expect_pcm(127);
    /* Relative volume commands and their releases must not double-apply. */
    operation(21,AVRCP_OPERATION_ID_VOLUME_DOWN,1);expect_pcm(114);
    operation(21,AVRCP_OPERATION_ID_VOLUME_DOWN,0);expect_pcm(114);
    operation(21,AVRCP_OPERATION_ID_PLAY,1);expect_pcm(114);
    absolute_volume(21,0);operation(21,AVRCP_OPERATION_ID_VOLUME_DOWN,1);expect_pcm(0);
    operation(21,AVRCP_OPERATION_ID_VOLUME_UP,1);expect_pcm(13);
    absolute_volume(21,127);operation(21,AVRCP_OPERATION_ID_VOLUME_UP,1);expect_pcm(127);
    /* Another peer's unknown control ID must not affect current playback. */
    absolute_volume(99,0);expect_pcm(127);
    /* A real second control profile exists but does not own this audio. */
    uint8_t other[14]={HCI_EVENT_AVRCP_META,12,AVRCP_SUBEVENT_CONNECTION_ESTABLISHED};
    little_endian_store_16(other,4,31);reverse_bd_addr(address,other+6);other[6]^=1;
    control_handler(HCI_EVENT_PACKET,0,other,sizeof(other));
    assert(peer_for_avrcp(31) && !peer_for_avrcp(31)->cid);
    absolute_volume(31,0);expect_pcm(127);
    released(0,31);assert(!peer_for_avrcp(31));
    /* Audio reconnects while its existing control channel remains alive. */
    released(1,11);assert(peer_for_avrcp(21) && !peer_for_cid(11));
    absolute_volume(21,32);audio_connected(12);attach_pcm(12);expect_pcm(32);
    released(0,21);assert(!peer_for_avrcp(21) && peer_for_cid(12));
    released(1,12);assert(!peers);
    /* Also cover the usual A2DP-before-AVRCP order and control reconnection. */
    audio_connected(13);attach_pcm(13);control_connected(22);
    absolute_volume(22,63);expect_pcm(63);
    released(0,22);control_connected(23);assert(notified_volume==63);
    absolute_volume(22,0);expect_pcm(63);
    absolute_volume(23,0);expect_pcm(0);
    control_connected(24);assert(disconnected_control==23);
    released(0,23);absolute_volume(23,127);expect_pcm(0);
    absolute_volume(24,64);expect_pcm(64);
    bd_addr_copy(requested_peer,address);requested_peer_valid=1;
    control_handler(HCI_EVENT_PACKET,0,other,sizeof(other));
    assert(disconnected_control==31 && !peer_for_avrcp(31));
    expect_pcm(64);
    released(1,13);released(0,24);assert(!peers);
    receiver_shutdown();
    puts("PASS: both profile orders; early volume; absolute mute/max; relative press/release and clamps; unrelated ID; audio/control reconnects; actual PCM amplitude.");
}
static void test_name(void) {
    assert(!strcmp(bluetooth_name_get(),BLUETOOTH_NAME_DEFAULT));
    assert(bluetooth_name_set("Mini \"Desk\" \\ Speaker")==0);
    assert(!strcmp(bluetooth_name_json(),"\"Mini \\\"Desk\\\" \\\\ Speaker\""));
    assert(bluetooth_name_set("\xe5\xa3\xb0\xe6\xa1\xa5 Mini")==0);
    char valid[65],too_long[66];memset(valid,'a',64);valid[64]=0;
    memset(too_long,'a',65);too_long[65]=0;
    assert(bluetooth_name_set(valid)==0);
    const char *invalid[]={"","x00:00:00:00:00:00",too_long,"bad\nname","bad\177","\xc0\xaf","\xed\xa0\x80","\xf4\x90\x80\x80","\xe4\xb8","\xc2\x85","\xe2\x80\xa8"};
    for (unsigned i=0;i<sizeof(invalid)/sizeof(*invalid);i++) {
        assert(bluetooth_name_set(invalid[i])!=0);assert(!strcmp(bluetooth_name_get(),valid));
    }
    assert(bluetooth_name_set("Mini Speaker")==0);
    assert(receiver_init("synthetic speaker")==0);
    assert(!strcmp(advertised_name,"Mini Speaker"));assert(!strcmp(service_name,advertised_name));
    /* Walk EIR fields and verify the complete local name, including length. */
    int found=0;
    for (size_t pos=0;pos<sizeof(advertised_inquiry)&&advertised_inquiry[pos];) {
        size_t length=advertised_inquiry[pos];assert(pos+length<sizeof(advertised_inquiry));
        if(advertised_inquiry[pos+1]==9) {
            assert(length==strlen(advertised_name)+1);
            assert(!memcmp(advertised_inquiry+pos+2,advertised_name,length-1));found=1;
            assert(advertised_inquiry[pos+length+1]==0);
        }
        pos+=length+1;
    }
    assert(found);receiver_shutdown();
    puts("PASS: custom name reaches GAP, EIR and SDP; UTF-8 and byte limits; invalid input preserves previous name; JSON escaping.");
}
int main(int argc,char **argv) {
    test_volume();
    if(argc==1 || strcmp(argv[1],"--volume-only"))test_name();
    return 0;
}
