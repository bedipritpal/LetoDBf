/* Benchmark local de criptografia, sem acesso a dados ou à rede.
 * Compilar com Harbour e OpenSSL disponíveis
 * hbmk2 tests/bench_network_crypto.prg tests/bench_network_crypto_ciphers.c -lcrypto -gtstd
 *
 * Mede cifragem Blowfish do Harbour em CBC e ChaCha20-Poly1305 via
 * OpenSSL EVP por mensagem. Não inclui LZ4, rede, padding ou descriptografia.
 */
PROCEDURE Main()
   LOCAL n
   FOR EACH n IN { 64, 1024, 16384 }
      ? BenchCiphers( n )
   NEXT
   ?
   RETURN
