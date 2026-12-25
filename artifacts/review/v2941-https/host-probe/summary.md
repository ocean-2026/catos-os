# v2.94.1 host HTTPS probe

| host | http | bytes | cipher | chain depth | leaf pkey / sigAlg |
|---|---|---|---|---|---|
| www.baidu.com | 200 | 2443 | TLS_AES_256_GCM_SHA384 | 2 | PKEY: id-ecPublicKey, 256 (bit); sigalg: ecdsa-with-SHA256 |
| httpbin.org | 200 | 8632 | TLS_AES_256_GCM_SHA384 | 2 | PKEY: id-ecPublicKey, 256 (bit); sigalg: ecdsa-with-SHA256 |
| cloudflare.com | 301 | 167 | TLS_AES_256_GCM_SHA384 | 2 | PKEY: id-ecPublicKey, 256 (bit); sigalg: ecdsa-with-SHA256 |
| bing.com | 301 | 0 | TLS_AES_256_GCM_SHA384 | 2 | PKEY: id-ecPublicKey, 256 (bit); sigalg: ecdsa-with-SHA256 |
| github.com | 200 | 532015 | TLS_AES_256_GCM_SHA384 | 2 | PKEY: id-ecPublicKey, 256 (bit); sigalg: ecdsa-with-SHA256 |
| www.qq.com | 501 | 325 | TLS_AES_256_GCM_SHA384 | 2 | PKEY: id-ecPublicKey, 256 (bit); sigalg: ecdsa-with-SHA256 |
| example.com | 200 | 577 | TLS_AES_256_GCM_SHA384 | 2 | PKEY: id-ecPublicKey, 256 (bit); sigalg: ecdsa-with-SHA256 |

> Deployment note: the outbound gateway intercepts TLS and presents its own EC P-256 chain; upstream site algorithms are not exposed here.