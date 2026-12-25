#include "hbapi.h"
#include "hbbfish.h"
#include <openssl/evp.h>
#include <time.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
HB_FUNC( BENCHCIPHERS )
{
   int size = hb_parni(1), i, j, n, outlen, finalLen;
   unsigned char input[16384], output[16416], key[32] = {0}, nonce[12] = {0}, tag[16];
   HB_BLOWFISH bf;
   EVP_CIPHER_CTX *ctx;
   clock_t a,b,c;
   double bfsec, csec;
   char result[256];
   if( size < 8 || size > 16384 || size % 8 ) { hb_retc("invalid size"); return; }
   memset(input, 0x42, size);
   hb_blowfishInit(&bf, (const char*)key, 16);
   n = (64 * 1024 * 1024) / size;
   a = clock();
   for(i=0; i<n; ++i) {
      HB_U32 x=0, y=0;
      for(j=0; j<size; j+=8) {
         HB_U32 l,r;
         memcpy(&l,input+j,4); memcpy(&r,input+j+4,4);
         x ^= l; y ^= r;
         hb_blowfishEncrypt(&bf,&x,&y);
         memcpy(output+j,&x,4); memcpy(output+j+4,&y,4);
      }
   }
   b=clock(); ctx=EVP_CIPHER_CTX_new();
   if(!ctx) { hb_retc("EVP error"); return; }
   for(i=0; i<n; ++i) {
      uint64_t ctr=(uint64_t)i;
      memcpy(nonce+4,&ctr,8);
      if(!EVP_EncryptInit_ex(ctx,EVP_chacha20_poly1305(),NULL,key,nonce) ||
         !EVP_EncryptUpdate(ctx,output,&outlen,input,size) ||
         !EVP_EncryptFinal_ex(ctx,output+outlen,&finalLen) ||
         !EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_AEAD_GET_TAG,16,tag)) {
         EVP_CIPHER_CTX_free(ctx); hb_retc("EVP error"); return;
      }
   }
   c=clock(); EVP_CIPHER_CTX_free(ctx);
   bfsec=(double)(b-a)/CLOCKS_PER_SEC; csec=(double)(c-b)/CLOCKS_PER_SEC;
   snprintf(result,sizeof(result),"%d bytes: Blowfish %.1f MB/s, ChaCha20-Poly1305 %.1f MB/s, %.2fx",
      size, 67.108864/bfsec,67.108864/csec,bfsec/csec);
   hb_retc(result);
}
