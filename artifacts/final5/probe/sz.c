typedef unsigned int uint32_t; typedef unsigned char uint8_t; typedef int int32_t;
typedef uint32_t block_id;
#define BR_URL_MAX 160
#define BR_STATUS_MAX 160
#define BR_HIST_MAX 8
#define BR_RUN_MAX 256
struct br_css {
    uint32_t fg, bg;
    int32_t  pad_l, pad_r, pad_t, pad_b;
    uint8_t  border_w;
    uint8_t  align;
    int32_t  req_w, req_h;
    int32_t  req_w_pct, req_h_pct;
    int32_t  max_w;
};
typedef struct br_inst {
    int in_use; int slot;
    char url[BR_URL_MAX]; char addr[BR_URL_MAX];
    int addr_len, addr_pos, addr_focused;
    char status[BR_STATUS_MAX]; char err_msg[BR_STATUS_MAX];
    block_id root, addr_blk, content, status_blk;
    int ok, bytes, nodes, blocks, status_code;
    uint32_t elapsed_ms; int error;
    uint32_t *phys; int pages; uint8_t *html;
    uint32_t *img_phys; int img_pages; uint8_t *img_buf; int img_w, img_h;
    char *pool; int pool_n;
    char run[BR_RUN_MAX]; int run_n;
    char (*hist)[BR_URL_MAX]; int hist_n; int hist_cur;
    int pos; int accent; block_id cur_row; struct br_css css_cur;
} br_inst_t;
int main(){
    unsigned s=(unsigned)sizeof(br_inst_t), c=(unsigned)sizeof(struct br_css);
    char out[120]; int n=0;
    unsigned v;
    #define P(K,V) { unsigned x=V; out[n]=0; char t[12]; int m=0; if(!x)t[m++]='0'; while(x){t[m++]='0'+x%10;x/=10;} while(m) out[n++]=t[--m]; out[n++]='\n'; }
    P("css",c); P("inst",s); P("total",s+16u);
    out[n]=0;
    for(int i=0;i<n;i++) { }
    return 0;
}
