#include <cstdlib>
#include <iostream>
#include <gmp.h>
int main(){ mpz_t a; mpz_init_set_ui(a, 7); std::cout << mpz_get_ui(a) << std::endl; return EXIT_SUCCESS; }
