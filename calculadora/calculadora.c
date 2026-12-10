/* Mailos Beta v0.1 - Calculadora (.app externo)
 *
 * Aplicativo EXTERNO no formato .app: NAO entra na ISO nem no pacote de
 * atualizacao. Quando instalado (SYS_INSTALAR_APP) fica em /aplicativos e
 * aparece em Configuracoes > Aplicativos; pode ser removido (SYS_REMOVER_APP).
 *
 * Programa de usuario avulso (ring 3), binario plano carregado em
 * 0x40FC0000 (src/userspace/app_externo.ld), usando apenas chamadas de
 * sistema: nada das bibliotecas do shell - e autocontido.
 *
 * O cabecalho no inicio do binario (cabecalho_app_t de mailos_abi.h) declara
 * o comando "calc": o shell o registra ao ler o .app instalado.
 *
 * Recompilar (fora do compilar.sh principal, de proposito):
 *   ./aplicativos/calculadora/compilar.sh
 *
 * Operacoes: + - * / % e parenteses. Comandos: ajuda, limpar, sair.
 */

#include "mailos_abi.h"

typedef unsigned int u32;

/* numeros de chamada de sistema (espelham src/include/mailos_abi.h) */
#define SYS_SAIR       0
#define SYS_ESCREVER   1
#define SYS_CEDER      3
#define SYS_LER_TECLA 13
#define SYS_LIMPAR    26

static int syscall(u32 num, u32 a1, u32 a2, u32 a3)
{
    int ret;
    __asm__ volatile("int $0x80"
                     : "=a"(ret)
                     : "a"(num), "b"(a1), "c"(a2), "d"(a3)
                     : "memory");
    return ret;
}

static void escrever(const char *texto)
{
    syscall(SYS_ESCREVER, (u32)texto, 0, 0);
}

static int texto_igual(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static void escrever_numero(int valor)
{
    char buf[12];
    int i = 0;
    u32 v;
    if (valor < 0) {
        escrever("-");
        v = (u32)(-(valor + 1)) + 1u;
    } else {
        v = (u32)valor;
    }
    if (v == 0) {
        escrever("0");
        return;
    }
    while (v > 0 && i < 11) {
        buf[i++] = (char)('0' + (int)(v % 10u));
        v /= 10u;
    }
    while (i > 0) {
        char s[2];
        s[0] = buf[--i];
        s[1] = 0;
        escrever(s);
    }
}

/* Le uma linha do teclado com eco e backspace; devolve o tamanho. */
static int ler_linha(char *buf, int max)
{
    int n = 0;
    for (;;) {
        int c = syscall(SYS_LER_TECLA, 0, 0, 0);
        if (c < 0) {              /* fila vazia: cede a CPU e tenta de novo */
            syscall(SYS_CEDER, 0, 0, 0);
            continue;
        }
        if (c == '\n' || c == '\r') {
            escrever("\n");
            buf[n] = 0;
            return n;
        }
        if (c == '\b') {
            if (n > 0) { n--; escrever("\b \b"); }
            continue;
        }
        if (c < 32 || c > 126) continue;
        if (n < max - 1) {
            char s[2];
            buf[n++] = (char)c;
            s[0] = (char)c;
            s[1] = 0;
            escrever(s);
        }
    }
}

/* --- avaliador de expressoes (descida recursiva) --------------------- */
/* erro: 0 = ok, 1 = expressao invalida, 2 = divisao por zero */
static const char *cursor;
static int erro;

static void pular_espacos(void)
{
    while (*cursor == ' ' || *cursor == '\t') cursor++;
}

static int expr(void);

static int numero(void)
{
    u32 v = 0;
    int digitos = 0;
    pular_espacos();
    while (*cursor >= '0' && *cursor <= '9') {
        v = v * 10u + (u32)(*cursor - '0');
        if (v > 2147483647u) { erro = 1; return 0; }
        digitos++;
        cursor++;
    }
    if (!digitos) { erro = 1; return 0; }
    return (int)v;
}

static int fator(void)
{
    pular_espacos();
    if (*cursor == '(') {
        int v;
        cursor++;
        v = expr();
        if (erro) return 0;
        pular_espacos();
        if (*cursor != ')') { erro = 1; return 0; }
        cursor++;
        return v;
    }
    if (*cursor == '-') { cursor++; return -fator(); }
    if (*cursor == '+') { cursor++; return fator(); }
    return numero();
}

static int termo(void)
{
    int v = fator();
    for (;;) {
        char op;
        int d;
        if (erro) return 0;
        pular_espacos();
        op = *cursor;
        if (op != '*' && op != '/' && op != '%') return v;
        cursor++;
        d = fator();
        if (erro) return 0;
        if ((op == '/' || op == '%') && d == 0) { erro = 2; return 0; }
        if (op == '*') v = v * d;
        else if (op == '/') v = v / d;
        else v = v % d;
    }
}

static int expr(void)
{
    int v = termo();
    for (;;) {
        char op;
        int d;
        if (erro) return 0;
        pular_espacos();
        op = *cursor;
        if (op != '+' && op != '-') return v;
        cursor++;
        d = termo();
        if (erro) return 0;
        v = (op == '+') ? v + d : v - d;
    }
}

void _start(void);

/* Cabecalho lido pelo shell ao procurar o comando: o proprio .app declara
 * que registra "calc". Fica em .inicio, no comeco do binario. */
__attribute__((section(".inicio"), used))
const cabecalho_app_t cabecalho_app = {
    MAILOS_APP_MAGIA,
    MAILOS_APP_VERSAO,
    "calc",
    (unsigned int)_start,
};

__attribute__((section(".text._start")))
void _start(void)
{
    char linha[128];

    escrever("Calculadora do Mailos - digite uma expressao (ex.: (2+3)*4)\n");
    escrever("Comandos: ajuda, limpar, sair\n\n");

    for (;;) {
        int n;
        int resultado;
        escrever("calc> ");
        n = ler_linha(linha, sizeof(linha));
        if (n == 0) continue;

        if (texto_igual(linha, "sair") || texto_igual(linha, "q")) {
            escrever("Ate mais!\n");
            return;   /* volta ao shell */
        }
        if (texto_igual(linha, "ajuda")) {
            escrever("Operacoes: + - * / % e parenteses.\n"
                     "Ex.: 12 + 3 * (4 - 1)\n");
            continue;
        }
        if (texto_igual(linha, "limpar")) {
            syscall(SYS_LIMPAR, 0, 0, 0);
            continue;
        }

        cursor = linha;
        erro = 0;
        resultado = expr();
        pular_espacos();
        if (!erro && *cursor != 0) erro = 1;   /* sobrou texto: invalida */
        if (erro == 1) {
            escrever("Erro: expressao invalida\n");
        } else if (erro == 2) {
            escrever("Erro: divisao por zero\n");
        } else {
            escrever("= ");
            escrever_numero(resultado);
            escrever("\n");
        }
    }
}
