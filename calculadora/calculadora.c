/* Mailos Beta v0.1 - Calculadora (.app externo, com janela)
 *
 * Aplicativo EXTERNO no formato .app: NAO entra na ISO nem no pacote de
 * atualizacao. Quando instalado (SYS_INSTALAR_APP) fica em /aplicativos e
 * aparece em Configuracoes > Aplicativos; pode ser removido (SYS_REMOVER_APP).
 *
 * Binario plano carregado pelo shell em 0x40FC0000
 * (src/userspace/app_externo.ld). Como e compilado separado do shell, nao
 * conhece as bibliotecas graficas: recebe do shell a tabela api_apps_t
 * (src/include/api_apps.h) e desenha por ela (libjanela/libfer).
 *
 * O cabecalho no inicio do binario (cabecalho_app_t de mailos_abi.h) declara
 * o comando "calc" e a descricao "calculadora": o shell os registra ao ler o
 * .app instalado.
 *
 * Recompilar (fora do compilar.sh principal, de proposito):
 *   ./pacotes/calculadora/compilar.sh
 *
 * Operacoes: + - * / % e parenteses. Mouse nos botoes ou teclado
 * (Enter =, backspace apaga, C limpa). A janela fecha pelo X.
 */

#include "api_apps.h"
#include "fonte5x7.h"

typedef unsigned int u32;

/* numeros de chamada de sistema usados aqui */
#define SYS_ESCREVER 1
#define SYS_CEDER    3

static int syscall(u32 num, u32 a1, u32 a2, u32 a3)
{
    int ret;
    __asm__ volatile("int $0x80"
                     : "=a"(ret)
                     : "a"(num), "b"(a1), "c"(a2), "d"(a3)
                     : "memory");
    return ret;
}

static const api_apps_t *api;
static int janela;

/* ------------------------------------------------------------------------- */
/* Cores                                                                     */
/* ------------------------------------------------------------------------- */
#define COR_FUNDO      FER_RGB(248, 250, 253)
#define COR_BRANCO     FER_RGB(255, 255, 255)
#define COR_BORDA      FER_RGB(198, 208, 222)
#define COR_TEXTO      FER_RGB(43, 58, 85)
#define COR_AZUL       FER_RGB(52, 101, 164)
#define COR_AZUL_CLARO FER_RGB(216, 230, 247)
#define COR_VERMELHO   FER_RGB(190, 55, 55)
#define COR_DISPLAY    FER_RGB(255, 255, 255)

/* ------------------------------------------------------------------------- */
/* Texto 5x7 (fonte5x7.h)                                                     */
/* ------------------------------------------------------------------------- */
static int texto_comprimento(const char *t)
{
    int n = 0;
    while (t[n]) n++;
    return n;
}

static void texto_copiar(char *destino, const char *origem, int maximo)
{
    int i = 0;
    while (origem[i] && i < maximo - 1) { destino[i] = origem[i]; i++; }
    destino[i] = 0;
}

static void texto_concatenar(char *destino, const char *origem, int maximo)
{
    int n = texto_comprimento(destino);
    int i = 0;
    while (origem[i] && n < maximo - 1) destino[n++] = origem[i++];
    destino[n] = 0;
}

static int glifo_avanco(int escala)
{
    return 6 * escala;
}

static void texto_desenhar(fer_buffer_t *b, int x, int y, const char *t,
                           u32 cor, int escala)
{
    for (; *t; t++) {
        const unsigned char *linhas = fonte5x7_glifo(*t);
        if (linhas) {
            for (int l = 0; l < 7; l++)
                for (int c = 0; c < 5; c++)
                    if (linhas[l] & (0x10 >> c))
                        api->fer_retangulo(b, x + c * escala, y + l * escala,
                                           escala, escala, cor);
        }
        x += glifo_avanco(escala);
    }
}

static void texto_centrado(fer_buffer_t *b, int x, int y, int largura,
                           const char *t, u32 cor, int escala)
{
    int tx = x + (largura - texto_comprimento(t) * glifo_avanco(escala)) / 2;
    if (tx < x) tx = x;
    texto_desenhar(b, tx, y, t, cor, escala);
}

static void numero_texto(int valor, char *saida, int maximo)
{
    char invertido[16];
    int n = 0, pos = 0;
    u32 v;
    if (maximo <= 0) return;
    if (valor < 0) {
        saida[pos++] = '-';
        v = (u32)(-(valor + 1)) + 1u;
    } else {
        v = (u32)valor;
    }
    if (!v) invertido[n++] = '0';
    while (v && n < (int)sizeof(invertido)) {
        invertido[n++] = (char)('0' + (int)(v % 10u));
        v /= 10u;
    }
    while (n > 0 && pos < maximo - 1) saida[pos++] = invertido[--n];
    saida[pos] = 0;
}

/* ------------------------------------------------------------------------- */
/* Avaliador de expressoes (descida recursiva)                                */
/* ------------------------------------------------------------------------- */
/* erro_expr: 0 = ok, 1 = expressao invalida, 2 = divisao por zero */
static const char *cursor_expr;
static int erro_expr;

static void pular_espacos(void)
{
    while (*cursor_expr == ' ' || *cursor_expr == '\t') cursor_expr++;
}

static int expr(void);

static int numero(void)
{
    u32 v = 0;
    int digitos = 0;
    pular_espacos();
    while (*cursor_expr >= '0' && *cursor_expr <= '9') {
        v = v * 10u + (u32)(*cursor_expr - '0');
        if (v > 2147483647u) { erro_expr = 1; return 0; }
        digitos++;
        cursor_expr++;
    }
    if (!digitos) { erro_expr = 1; return 0; }
    return (int)v;
}

static int fator(void)
{
    pular_espacos();
    if (*cursor_expr == '(') {
        int v;
        cursor_expr++;
        v = expr();
        if (erro_expr) return 0;
        pular_espacos();
        if (*cursor_expr != ')') { erro_expr = 1; return 0; }
        cursor_expr++;
        return v;
    }
    if (*cursor_expr == '-') { cursor_expr++; return -fator(); }
    if (*cursor_expr == '+') { cursor_expr++; return fator(); }
    return numero();
}

static int termo(void)
{
    int v = fator();
    for (;;) {
        char op;
        int d;
        if (erro_expr) return 0;
        pular_espacos();
        op = *cursor_expr;
        if (op != '*' && op != '/' && op != '%') return v;
        cursor_expr++;
        d = fator();
        if (erro_expr) return 0;
        if ((op == '/' || op == '%') && d == 0) { erro_expr = 2; return 0; }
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
        if (erro_expr) return 0;
        pular_espacos();
        op = *cursor_expr;
        if (op != '+' && op != '-') return v;
        cursor_expr++;
        d = termo();
        if (erro_expr) return 0;
        v = (op == '+') ? v + d : v - d;
    }
}

/* ------------------------------------------------------------------------- */
/* Estado da calculadora                                                     */
/* ------------------------------------------------------------------------- */
static char expressao[128];
static int resultado;
static int tem_resultado;
static int mostra_erro;

static void expressao_limpar(void)
{
    expressao[0] = 0;
    tem_resultado = 0;
    mostra_erro = 0;
}

static void expressao_acrescentar(char c)
{
    int n;
    if (tem_resultado) {
        if (c == '+' || c == '-' || c == '*' || c == '/' || c == '%') {
            char temp[16];
            numero_texto(resultado, temp, sizeof(temp));
            texto_copiar(expressao, temp, sizeof(expressao));
        } else {
            expressao[0] = 0;
        }
        tem_resultado = 0;
    }
    mostra_erro = 0;
    n = texto_comprimento(expressao);
    if (n < (int)sizeof(expressao) - 1) {
        expressao[n] = c;
        expressao[n + 1] = 0;
    }
}

static void expressao_apagar(void)
{
    int n;
    if (tem_resultado) {
        tem_resultado = 0;
        mostra_erro = 0;
        return;
    }
    n = texto_comprimento(expressao);
    if (n > 0) expressao[n - 1] = 0;
    mostra_erro = 0;
}

static void avaliar(void)
{
    int v;
    if (!expressao[0]) return;
    cursor_expr = expressao;
    erro_expr = 0;
    v = expr();
    pular_espacos();
    if (!erro_expr && *cursor_expr) erro_expr = 1;
    if (erro_expr) {
        mostra_erro = 1;
        tem_resultado = 0;
    } else {
        resultado = v;
        tem_resultado = 1;
        mostra_erro = 0;
    }
}

/* ------------------------------------------------------------------------- */
/* Botoes e layout                                                           */
/* ------------------------------------------------------------------------- */
typedef struct {
    int x, y, largura, altura;
    char rotulo;
} botao_t;

static const char botoes[5][4] = {
    { '7', '8', '9', '/' },
    { '4', '5', '6', '*' },
    { '1', '2', '3', '-' },
    { '0', '(', ')', '+' },
    { '=', 'C', '%', '<' },
};

static botao_t botoes_layout[20];
static int botoes_total;
static int mouse_x, mouse_y;

static int display_x, display_y, display_largura, display_altura;

static void calcular_layout(int largura, int altura)
{
    int margem = 10;
    int coluna_largura, linha_altura, grade_y;

    botoes_total = 0;
    display_x = margem;
    display_y = margem;
    display_largura = largura - 2 * margem;
    if (display_largura < 20) display_largura = 20;
    display_altura = altura / 4;
    if (display_altura < 44) display_altura = 44;

    grade_y = display_y + display_altura + 8;
    coluna_largura = (largura - 2 * margem) / 4;
    linha_altura = (altura - grade_y - margem) / 5;
    if (linha_altura < 12) linha_altura = 12;

    for (int l = 0; l < 5; l++) {
        for (int c = 0; c < 4; c++) {
            botao_t *b = &botoes_layout[botoes_total++];
            b->rotulo = botoes[l][c];
            b->x = margem + c * coluna_largura + 2;
            b->y = grade_y + l * linha_altura + 2;
            b->largura = coluna_largura - 4;
            b->altura = linha_altura - 4;
        }
    }
}

static void botao_acao(char rotulo)
{
    if (rotulo == '=') avaliar();
    else if (rotulo == 'C') expressao_limpar();
    else if (rotulo == '<') expressao_apagar();
    else expressao_acrescentar(rotulo);
}

static void tecla(int caractere)
{
    if (caractere == '\n' || caractere == '\r' || caractere == '=') {
        avaliar();
        return;
    }
    if (caractere == '\b') { expressao_apagar(); return; }
    if (caractere == 'c' || caractere == 'C') { expressao_limpar(); return; }
    if ((caractere >= '0' && caractere <= '9') ||
        caractere == '+' || caractere == '-' || caractere == '*' ||
        caractere == '/' || caractere == '%' ||
        caractere == '(' || caractere == ')')
        expressao_acrescentar((char)caractere);
}

/* ------------------------------------------------------------------------- */
/* Desenho                                                                   */
/* ------------------------------------------------------------------------- */
static void desenhar(void)
{
    janela_superficie_t superficie;
    fer_buffer_t buffer;
    int largura, altura;

    if (api->janela_superficie(janela, &superficie) != 0) return;
    if (api->janela_buffer(janela, &buffer) != 0) return;
    largura = superficie.largura;
    altura = superficie.altura;
    calcular_layout(largura, altura);
    api->fer_limpar(&buffer, COR_FUNDO);

    /* visor */
    api->fer_retangulo(&buffer, display_x, display_y, display_largura,
                       display_altura, COR_BORDA);
    if (display_largura > 2 && display_altura > 2)
        api->fer_retangulo(&buffer, display_x + 1, display_y + 1,
                           display_largura - 2, display_altura - 2, COR_DISPLAY);
    {
        int escala = 2;
        int cabe = (display_largura - 16) / glifo_avanco(escala);
        const char *e = expressao;
        int n = texto_comprimento(expressao);
        char linha[128];
        if (cabe < 1) cabe = 1;
        if (n > cabe) e = expressao + (n - cabe);
        texto_copiar(linha, e, sizeof(linha));
        texto_desenhar(&buffer, display_x + 8, display_y + 8, linha,
                       COR_TEXTO, escala);
        if (tem_resultado) {
            char num[16];
            char res[24];
            numero_texto(resultado, num, sizeof(num));
            texto_copiar(res, "= ", sizeof(res));
            texto_concatenar(res, num, sizeof(res));
            texto_desenhar(&buffer, display_x + 8,
                           display_y + 8 + 7 * escala + 8, res, COR_AZUL,
                           escala);
        } else if (mostra_erro) {
            texto_desenhar(&buffer, display_x + 8,
                           display_y + 8 + 7 * escala + 8, "Erro", COR_VERMELHO,
                           escala);
        }
    }

    /* botoes */
    for (int i = 0; i < botoes_total; i++) {
        botao_t *b = &botoes_layout[i];
        int hover = mouse_x >= b->x && mouse_x < b->x + b->largura &&
                    mouse_y >= b->y && mouse_y < b->y + b->altura;
        u32 fundo = COR_BRANCO;
        u32 borda = COR_BORDA;
        u32 cor_texto = COR_TEXTO;
        int escala = 2;
        char rotulo[2];

        if (b->rotulo == '=') {
            fundo = COR_AZUL;
            borda = COR_AZUL;
            cor_texto = COR_BRANCO;
        } else if (hover) {
            fundo = COR_AZUL_CLARO;
        }
        api->fer_retangulo(&buffer, b->x, b->y, b->largura, b->altura, borda);
        if (b->largura > 2 && b->altura > 2)
            api->fer_retangulo(&buffer, b->x + 1, b->y + 1, b->largura - 2,
                               b->altura - 2, fundo);
        rotulo[0] = b->rotulo;
        rotulo[1] = 0;
        if (b->altura < 7 * escala + 4) escala = 1;
        texto_centrado(&buffer, b->x + 2,
                       b->y + (b->altura - 7 * escala) / 2,
                       b->largura - 4, rotulo, cor_texto, escala);
    }

    api->janela_atualizar(janela, 0, 0, largura, altura);
}

/* ------------------------------------------------------------------------- */
/* Entrada                                                                   */
/* ------------------------------------------------------------------------- */
void _start(const api_apps_t *api_entrada);

/* Cabecalho lido pelo shell ao procurar o comando: o proprio .app declara
 * que registra "calc" e como se descreve em "ajuda". Fica em .inicio, no
 * comeco do binario. */
__attribute__((section(".inicio"), used))
const cabecalho_app_t cabecalho_app = {
    MAILOS_APP_MAGIA,
    MAILOS_APP_VERSAO,
    "calc",
    "calculadora",
    (unsigned int)_start,
};

__attribute__((section(".text._start")))
void _start(const api_apps_t *api_entrada)
{
    int precisa_redesenhar = 1;

    api = api_entrada;
    if (!api || api->versao != API_APPS_VERSAO) {
        syscall(SYS_ESCREVER, (u32)"calc: API incompativel com o shell\n", 0, 0);
        return;
    }

    janela = api->janela_abrir("CALCULADORA", 150, 100, 340, 420);
    if (janela < 0) {
        syscall(SYS_ESCREVER, (u32)"calc: nao foi possivel abrir a janela\n", 0, 0);
        return;
    }

    for (;;) {
        grafico_evento_t evento;
        int teve = 0;

        while (api->janela_evento_janela(janela, &evento)) {
            teve = 1;
            if (evento.tipo == GRAF_EVENTO_MOVER) {
                mouse_x = evento.x;
                mouse_y = evento.y;
                precisa_redesenhar = 1;
            } else if (evento.tipo == GRAF_EVENTO_BOTAO_BAIXO) {
                for (int i = 0; i < botoes_total; i++) {
                    botao_t *b = &botoes_layout[i];
                    if (evento.x >= b->x && evento.x < b->x + b->largura &&
                        evento.y >= b->y && evento.y < b->y + b->altura) {
                        botao_acao(b->rotulo);
                        precisa_redesenhar = 1;
                        break;
                    }
                }
            } else if (evento.tipo == GRAF_EVENTO_TECLA) {
                tecla(evento.caractere);
                precisa_redesenhar = 1;
            }
        }

        if (!api->janela_ativa(janela)) break;
        if (precisa_redesenhar) {
            desenhar();
            precisa_redesenhar = 0;
        }
        if (!teve) syscall(SYS_CEDER, 0, 0, 0);
    }
}
