{ This Source Code Form is subject to the terms of the Mozilla Public
  License, v. 2.0. If a copy of the MPL was not distributed with this
  file, You can obtain one at https://mozilla.org/MPL/2.0/. }

{ A biblioteca do Enlace em Lazarus e Free Pascal (3.0 ou mais novo).

    var
      Regras: IEnlace;
      Media: IEnlaceValor;
    begin
      Regras := AbrirEnlace('regras.enlace', 64, 5);
      Media := Regras.Chamar('preco_medio', [Regras.Dinheiro(100), Regras.Inteiro(8)]);

  Valores e regras são interfaces: são soltos sozinhos. Um erro na regra levanta EEnlace, e a próxima chamada funciona.
  Os textos são 'string', em UTF-8, como no Lazarus. Um programa de
  console em Free Pascal no Windows precisa começar por SetMultiByteConversionCodePage(CP_UTF8), que o Lazarus faz nos programas com janelas.
  Para um caminho com acentos vindo de ParamStr, use ParamStrUTF8, da unidade LazUTF8. }
unit enlace;

{$MODE OBJFPC}{$H+}

interface

uses
  SysUtils;

type
  TEnlaceTipo = (etNulo, etInteiro, etDecimal, etBooleano, etData, etTexto, etLista, etTipo, etCaso, etOutro);

  { Codigo: 1 erro no programa, 2 pedido inválido, 3 passou de um limite, 4 a instância terminou, 5 o valor não tem endereço,
    6 o tipo é privado, 7 faltou memória }
  EEnlace = class(Exception)
  private
    FCodigo: Integer;
  public
    constructor Create(ACodigo: Integer; const AMensagem: string);
    property Codigo: Integer read FCodigo;
  end;

  IEnlaceValor = interface
    ['{6B0F2C1E-5B0A-4C0E-9A57-2F6B7D3E1A01}']
    function Tipo: TEnlaceTipo;
    function Texto: string;                { de qualquer valor, como 'imprimir' mostra }
    function Inteiro: Int64;
    function Booleano: Boolean;
    function Dinheiro: Currency;           { até 4 casas; com mais, é erro: arredonde na regra }
    function Data: TDateTime;
    function Nome: string;                 { do 'tipo', sem apelido, ou Algo, Nada, Ok e Erro }
    function Endereco: string;             { o que Novo aceita para criar outro do mesmo 'tipo', como 'vendas.p.Produto' }
    function Tamanho: Integer;             { itens da lista ou campos do 'tipo' }
    function Item(Posicao: Integer): IEnlaceValor;   { a partir de 0 }
    function Campo(const ANome: string): IEnlaceValor;
    function NomeDoCampo(Posicao: Integer): string;
    function Conteudo: IEnlaceValor;       { de Algo, Ok e Erro }
    function Alca: Pointer;
  end;

  IEnlace = interface
    ['{6B0F2C1E-5B0A-4C0E-9A57-2F6B7D3E1A02}']
    function Inteiro(Valor: Int64): IEnlaceValor;
    function Decimal(const Valor: string): IEnlaceValor;   { '1234.56', com ponto; exato, até 38 dígitos }
    function Dinheiro(Valor: Currency): IEnlaceValor;
    function Booleano(Valor: Boolean): IEnlaceValor;
    function Data(Valor: TDateTime): IEnlaceValor;
    function Texto(const Valor: string): IEnlaceValor;
    function Lista(const Itens: array of IEnlaceValor): IEnlaceValor;
    { o de um módulo é 'apelido.Nome', com quantos apelidos forem precisos; vale também para Chamar }
    function Novo(const ATipo: string; const Campos: array of IEnlaceValor): IEnlaceValor;
    function Algo(const Valor: IEnlaceValor): IEnlaceValor;
    function Nada: IEnlaceValor;
    function Chamar(const Funcao: string; const Argumentos: array of IEnlaceValor): IEnlaceValor;
    function Saida: string;                { o que a última chamada escreveu com 'imprimir' }
    function Encerrada: Boolean;
  end;

{ Nenhum arquivo é acessível à regra, a não ser os das pastas em Ler e Gravar. 0 = sem limite. }
function AbrirEnlace(const Arquivo: string; MemoriaMB: Int64 = 0; Segundos: Int64 = 0): IEnlace; overload;
function AbrirEnlace(const Arquivo: string; MemoriaMB, Segundos: Int64; const Ler, Gravar: array of string): IEnlace; overload;
function AbrirEnlaceDeTexto(const Nome, Programa: string; MemoriaMB: Int64 = 0; Segundos: Int64 = 0): IEnlace;
function EnlaceVersao: string;

implementation

const
{$IFDEF MSWINDOWS}
  BIBLIOTECA = 'enlace.dll';
{$ELSE}
  {$IFDEF DARWIN}
  BIBLIOTECA = 'libenlace.dylib';
  {$ELSE}
  BIBLIOTECA = 'libenlace.so';
  {$ENDIF}
{$ENDIF}

type
  PAlcas = ^Pointer;

function enlace_versao: PAnsiChar; cdecl; external BIBLIOTECA name 'enlace_versao';
function enlace_criar: Pointer; cdecl; external BIBLIOTECA name 'enlace_criar';
procedure enlace_destruir(I: Pointer); cdecl; external BIBLIOTECA name 'enlace_destruir';
function enlace_limitar(I: Pointer; MemoriaMB, Segundos: Int64): Integer; cdecl; external BIBLIOTECA name 'enlace_limitar';
function enlace_autorizar(I: Pointer; Pasta: PAnsiChar; Acesso: Integer): Integer; cdecl; external BIBLIOTECA name 'enlace_autorizar';
function enlace_carregar_arquivo(I: Pointer; Caminho: PAnsiChar): Integer; cdecl; external BIBLIOTECA name 'enlace_carregar_arquivo';
function enlace_carregar_texto(I: Pointer; Nome, Programa: PAnsiChar): Integer; cdecl; external BIBLIOTECA name 'enlace_carregar_texto';
function enlace_chamar(I: Pointer; Funcao: PAnsiChar; Argumentos: PAlcas; Quantos: Integer; out Resultado: Pointer): Integer; cdecl; external BIBLIOTECA name 'enlace_chamar';
function enlace_erro(I: Pointer): PAnsiChar; cdecl; external BIBLIOTECA name 'enlace_erro';
function enlace_saida(I: Pointer): PAnsiChar; cdecl; external BIBLIOTECA name 'enlace_saida';
function enlace_encerrada(I: Pointer): Integer; cdecl; external BIBLIOTECA name 'enlace_encerrada';
function enlace_novo_inteiro(I: Pointer; Valor: Int64): Pointer; cdecl; external BIBLIOTECA name 'enlace_novo_inteiro';
function enlace_novo_decimal(I: Pointer; Valor: PAnsiChar): Pointer; cdecl; external BIBLIOTECA name 'enlace_novo_decimal';
function enlace_novo_booleano(I: Pointer; Valor: Integer): Pointer; cdecl; external BIBLIOTECA name 'enlace_novo_booleano';
function enlace_novo_data(I: Pointer; Valor: PAnsiChar): Pointer; cdecl; external BIBLIOTECA name 'enlace_novo_data';
function enlace_novo_texto(I: Pointer; Valor: PAnsiChar): Pointer; cdecl; external BIBLIOTECA name 'enlace_novo_texto';
function enlace_novo_lista(I: Pointer): Pointer; cdecl; external BIBLIOTECA name 'enlace_novo_lista';
function enlace_adicionar(Lista, Item: Pointer): Integer; cdecl; external BIBLIOTECA name 'enlace_adicionar';
function enlace_novo_tipo(I: Pointer; Nome: PAnsiChar; Campos: PAlcas; Quantos: Integer): Pointer; cdecl; external BIBLIOTECA name 'enlace_novo_tipo';
function enlace_novo_caso(I: Pointer; Caso: PAnsiChar; Conteudo: Pointer): Pointer; cdecl; external BIBLIOTECA name 'enlace_novo_caso';
function enlace_tipo(V: Pointer): Integer; cdecl; external BIBLIOTECA name 'enlace_tipo';
function enlace_inteiro(V: Pointer): Int64; cdecl; external BIBLIOTECA name 'enlace_inteiro';
function enlace_booleano(V: Pointer): Integer; cdecl; external BIBLIOTECA name 'enlace_booleano';
function enlace_texto(V: Pointer): PAnsiChar; cdecl; external BIBLIOTECA name 'enlace_texto';
function enlace_nome(V: Pointer): PAnsiChar; cdecl; external BIBLIOTECA name 'enlace_nome';
function enlace_endereco(V: Pointer; out Endereco: PAnsiChar): Integer; cdecl; external BIBLIOTECA name 'enlace_endereco';
function enlace_tamanho(V: Pointer): Integer; cdecl; external BIBLIOTECA name 'enlace_tamanho';
function enlace_nome_do_campo(V: Pointer; Posicao: Integer): PAnsiChar; cdecl; external BIBLIOTECA name 'enlace_nome_do_campo';
function enlace_item(V: Pointer; Posicao: Integer): Pointer; cdecl; external BIBLIOTECA name 'enlace_item';
function enlace_campo(V: Pointer; Nome: PAnsiChar): Pointer; cdecl; external BIBLIOTECA name 'enlace_campo';
function enlace_conteudo(V: Pointer): Pointer; cdecl; external BIBLIOTECA name 'enlace_conteudo';
procedure enlace_soltar(V: Pointer); cdecl; external BIBLIOTECA name 'enlace_soltar';

type
  { 'string' já é UTF-8, e uma conversão estragaria os acentos em programas de console }
  TUtf8 = RawByteString;

  TInstancia = class(TInterfacedObject, IEnlace)
  private
    FAlca: Pointer;
    procedure Conferir(Codigo: Integer);
    function Entregar(V: Pointer): IEnlaceValor;
    procedure Preparar(MemoriaMB, Segundos: Int64; const Ler, Gravar: array of string);
    function Caso(const Nome: TUtf8; const Valor: IEnlaceValor): IEnlaceValor;
  public
    destructor Destroy; override;
    function Inteiro(Valor: Int64): IEnlaceValor;
    function Decimal(const Valor: string): IEnlaceValor;
    function Dinheiro(Valor: Currency): IEnlaceValor;
    function Booleano(Valor: Boolean): IEnlaceValor;
    function Data(Valor: TDateTime): IEnlaceValor;
    function Texto(const Valor: string): IEnlaceValor;
    function Lista(const Itens: array of IEnlaceValor): IEnlaceValor;
    function Novo(const ATipo: string; const Campos: array of IEnlaceValor): IEnlaceValor;
    function Algo(const Valor: IEnlaceValor): IEnlaceValor;
    function Nada: IEnlaceValor;
    function Chamar(const Funcao: string; const Argumentos: array of IEnlaceValor): IEnlaceValor;
    function Saida: string;
    function Encerrada: Boolean;
  end;

  TValor = class(TInterfacedObject, IEnlaceValor)
  private
    FAlca: Pointer;
    FDono: TInstancia;
    FVivo: IEnlace;   { a instância dura enquanto houver um valor dela }
    procedure Exigir(ATipo: TEnlaceTipo; const Oque: string);
  public
    constructor Create(ADono: TInstancia; AAlca: Pointer);
    destructor Destroy; override;
    function Tipo: TEnlaceTipo;
    function Texto: string;
    function Inteiro: Int64;
    function Booleano: Boolean;
    function Dinheiro: Currency;
    function Data: TDateTime;
    function Nome: string;
    function Endereco: string;
    function Tamanho: Integer;
    function Item(Posicao: Integer): IEnlaceValor;
    function Campo(const ANome: string): IEnlaceValor;
    function NomeDoCampo(Posicao: Integer): string;
    function Conteudo: IEnlaceValor;
    function Alca: Pointer;
  end;

  TAlcas = array of Pointer;

function ParaUtf8(const S: string): TUtf8;
begin
  Result := S;
end;

function DeUtf8(P: PAnsiChar): string;
begin
  SetString(Result, P, StrLen(P));
end;

{ ponto decimal, qualquer que seja a configuração do computador }
function ComPonto: TFormatSettings;
begin
  Result := DefaultFormatSettings;
  Result.DecimalSeparator := '.';
  Result.ThousandSeparator := #0;
end;

function AlcasDe(const Valores: array of IEnlaceValor): TAlcas;
var
  K: Integer;
begin
  Result := nil;
  SetLength(Result, Length(Valores) + 1);   { nunca vazio, para ter um endereço }
  for K := 0 to High(Valores) do
    if Valores[K] <> nil then
      Result[K] := Valores[K].Alca
    else
      Result[K] := nil;
end;

function EnlaceVersao: string;
begin
  Result := DeUtf8(enlace_versao);
end;

function AbrirEnlace(const Arquivo: string; MemoriaMB, Segundos: Int64; const Ler, Gravar: array of string): IEnlace;
var
  I: TInstancia;
begin
  I := TInstancia.Create;
  Result := I;
  I.Preparar(MemoriaMB, Segundos, Ler, Gravar);
  I.Conferir(enlace_carregar_arquivo(I.FAlca, PAnsiChar(ParaUtf8(Arquivo))));
end;

function AbrirEnlace(const Arquivo: string; MemoriaMB, Segundos: Int64): IEnlace;
begin
  Result := AbrirEnlace(Arquivo, MemoriaMB, Segundos, [], []);
end;

function AbrirEnlaceDeTexto(const Nome, Programa: string; MemoriaMB, Segundos: Int64): IEnlace;
var
  I: TInstancia;
begin
  I := TInstancia.Create;
  Result := I;
  I.Preparar(MemoriaMB, Segundos, [], []);
  I.Conferir(enlace_carregar_texto(I.FAlca, PAnsiChar(ParaUtf8(Nome)), PAnsiChar(ParaUtf8(Programa))));
end;

{ EEnlace }

constructor EEnlace.Create(ACodigo: Integer; const AMensagem: string);
begin
  inherited Create(AMensagem);
  FCodigo := ACodigo;
end;

{ TInstancia }

procedure TInstancia.Preparar(MemoriaMB, Segundos: Int64; const Ler, Gravar: array of string);
var
  K: Integer;
begin
  FAlca := enlace_criar;
  if FAlca = nil then
    raise EEnlace.Create(1, 'sem memória');
  Conferir(enlace_limitar(FAlca, MemoriaMB, Segundos));
  for K := 0 to High(Ler) do
    Conferir(enlace_autorizar(FAlca, PAnsiChar(ParaUtf8(Ler[K])), 1));
  for K := 0 to High(Gravar) do
    Conferir(enlace_autorizar(FAlca, PAnsiChar(ParaUtf8(Gravar[K])), 2));
end;

destructor TInstancia.Destroy;
begin
  enlace_destruir(FAlca);
  inherited;
end;

procedure TInstancia.Conferir(Codigo: Integer);
begin
  if Codigo <> 0 then
    raise EEnlace.Create(Codigo, DeUtf8(enlace_erro(FAlca)));
end;

function TInstancia.Entregar(V: Pointer): IEnlaceValor;
begin
  if V = nil then
    if Encerrada then Conferir(4) else Conferir(2);
  Result := TValor.Create(Self, V);
end;

function TInstancia.Inteiro(Valor: Int64): IEnlaceValor;
begin
  Result := Entregar(enlace_novo_inteiro(FAlca, Valor));
end;

function TInstancia.Decimal(const Valor: string): IEnlaceValor;
begin
  Result := Entregar(enlace_novo_decimal(FAlca, PAnsiChar(ParaUtf8(Valor))));
end;

function TInstancia.Dinheiro(Valor: Currency): IEnlaceValor;
begin
  Result := Decimal(CurrToStr(Valor, ComPonto));
end;

function TInstancia.Booleano(Valor: Boolean): IEnlaceValor;
begin
  Result := Entregar(enlace_novo_booleano(FAlca, Ord(Valor)));
end;

function TInstancia.Data(Valor: TDateTime): IEnlaceValor;
begin
  Result := Entregar(enlace_novo_data(FAlca, PAnsiChar(ParaUtf8(FormatDateTime('yyyy"-"mm"-"dd', Valor)))));
end;

function TInstancia.Texto(const Valor: string): IEnlaceValor;
begin
  if Pos(#0, Valor) > 0 then
    raise EEnlace.Create(2, 'um texto do Enlace não pode ter o caractere zero');
  Result := Entregar(enlace_novo_texto(FAlca, PAnsiChar(ParaUtf8(Valor))));
end;

function TInstancia.Lista(const Itens: array of IEnlaceValor): IEnlaceValor;
var
  K: Integer;
  Alcas: TAlcas;
begin
  Alcas := AlcasDe(Itens);
  Result := Entregar(enlace_novo_lista(FAlca));
  for K := 0 to High(Itens) do
    Conferir(enlace_adicionar(Result.Alca, Alcas[K]));
end;

function TInstancia.Novo(const ATipo: string; const Campos: array of IEnlaceValor): IEnlaceValor;
var
  Alcas: TAlcas;
begin
  Alcas := AlcasDe(Campos);
  Result := Entregar(enlace_novo_tipo(FAlca, PAnsiChar(ParaUtf8(ATipo)), @Alcas[0], Length(Campos)));
end;

function TInstancia.Caso(const Nome: TUtf8; const Valor: IEnlaceValor): IEnlaceValor;
var
  Conteudo: Pointer;
begin
  Conteudo := nil;
  if Valor <> nil then
    Conteudo := Valor.Alca;
  Result := Entregar(enlace_novo_caso(FAlca, PAnsiChar(Nome), Conteudo));
end;

function TInstancia.Algo(const Valor: IEnlaceValor): IEnlaceValor;
begin
  Result := Caso('Algo', Valor);
end;

function TInstancia.Nada: IEnlaceValor;
begin
  Result := Caso('Nada', nil);
end;

function TInstancia.Chamar(const Funcao: string; const Argumentos: array of IEnlaceValor): IEnlaceValor;
var
  Alcas: TAlcas;
  R: Pointer;
begin
  Alcas := AlcasDe(Argumentos);
  Conferir(enlace_chamar(FAlca, PAnsiChar(ParaUtf8(Funcao)), @Alcas[0], Length(Argumentos), R));
  Result := Entregar(R);
end;

function TInstancia.Saida: string;
begin
  Result := DeUtf8(enlace_saida(FAlca));
end;

function TInstancia.Encerrada: Boolean;
begin
  Result := enlace_encerrada(FAlca) <> 0;
end;

{ TValor }

constructor TValor.Create(ADono: TInstancia; AAlca: Pointer);
begin
  inherited Create;
  FDono := ADono;
  FVivo := ADono;
  FAlca := AAlca;
end;

destructor TValor.Destroy;
begin
  enlace_soltar(FAlca);
  inherited;   { só agora FVivo solta a instância }
end;

procedure TValor.Exigir(ATipo: TEnlaceTipo; const Oque: string);
begin
  if Tipo <> ATipo then
    raise EEnlace.Create(2, 'o valor ''' + Texto + ''' não é ' + Oque);
end;

function TValor.Tipo: TEnlaceTipo;
begin
  Result := TEnlaceTipo(enlace_tipo(FAlca));
end;

function TValor.Texto: string;
begin
  Result := DeUtf8(enlace_texto(FAlca));
end;

function TValor.Inteiro: Int64;
begin
  Exigir(etInteiro, 'um inteiro');
  Result := enlace_inteiro(FAlca);
end;

function TValor.Booleano: Boolean;
begin
  Exigir(etBooleano, 'um booleano');
  Result := enlace_booleano(FAlca) <> 0;
end;

function TValor.Dinheiro: Currency;
var
  S: string;
begin
  Exigir(etDecimal, 'um decimal');
  S := Texto;
  if (Pos('.', S) > 0) and (Length(S) - Pos('.', S) > 4) then
    raise EEnlace.Create(2, S + ' tem mais de 4 casas, e não cabe em Currency');
  Result := StrToCurr(S, ComPonto);
end;

function TValor.Data: TDateTime;
var
  S: string;
begin
  Exigir(etData, 'uma data');
  S := Texto;
  Result := EncodeDate(StrToInt(Copy(S, 1, 4)), StrToInt(Copy(S, 6, 2)), StrToInt(Copy(S, 9, 2)));
end;

function TValor.Nome: string;
begin
  Result := DeUtf8(enlace_nome(FAlca));
end;

function TValor.Endereco: string;
var
  P: PAnsiChar;
begin
  FDono.Conferir(enlace_endereco(FAlca, P));
  Result := DeUtf8(P);
end;

function TValor.Tamanho: Integer;
begin
  Result := enlace_tamanho(FAlca);
end;

function TValor.Item(Posicao: Integer): IEnlaceValor;
begin
  Result := FDono.Entregar(enlace_item(FAlca, Posicao));
end;

function TValor.Campo(const ANome: string): IEnlaceValor;
begin
  Result := FDono.Entregar(enlace_campo(FAlca, PAnsiChar(ParaUtf8(ANome))));
end;

function TValor.NomeDoCampo(Posicao: Integer): string;
begin
  Result := DeUtf8(enlace_nome_do_campo(FAlca, Posicao));
end;

function TValor.Conteudo: IEnlaceValor;
begin
  Result := FDono.Entregar(enlace_conteudo(FAlca));
end;

function TValor.Alca: Pointer;
begin
  Result := FAlca;
end;

end.
