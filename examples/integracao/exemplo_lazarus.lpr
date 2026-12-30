{ Executa as regras de regras.enlace em um programa em Free Pascal ou Lazarus:

    fpc exemplo_lazarus.lpr

  A biblioteca (enlace.dll, libenlace.so ou libenlace.dylib) e regras.enlace ficam na pasta do programa, de onde ele é executado. }
program exemplo_lazarus;

{$MODE OBJFPC}{$H+}
{$IFDEF UNIX}{$LINKLIB c}{$ENDIF}

uses
  {$IFDEF MSWINDOWS}Windows, {$ENDIF}
  SysUtils, enlace;

procedure Cobrar(const Regras: IEnlace; const Cliente: string; const Itens: IEnlaceValor);
var
  Resultado, Cobranca: IEnlaceValor;
begin
  Resultado := Regras.Chamar('cobrar', [Regras.Novo('Venda', [Regras.Texto(Cliente), Itens, Regras.Data(EncodeDate(2026, 12, 30))])]);
  if Resultado.Nome = 'Ok' then
  begin
    Cobranca := Resultado.Conteudo;
    Writeln('Cobrar de ', Cliente, ': ', Cobranca.Campo('total').Texto, ', até ', Cobranca.Campo('vencimento').Texto);
  end
  else
    Writeln('Recusada: ', Resultado.Conteudo.Texto);
end;

procedure PrecoMedio(const Regras: IEnlace; Total: Currency; Quantidade: Integer);
var
  Media: IEnlaceValor;
begin
  try
    Media := Regras.Chamar('preco_medio', [Regras.Dinheiro(Total), Regras.Inteiro(Quantidade)]);
    Writeln('Preço médio: ', Media.Texto);
  except
    on Erro: EEnlace do
      Writeln('Erro na regra: ', Erro.Message);
  end;
end;

procedure Executar;
var
  Regras: IEnlace;
begin
  Regras := AbrirEnlace('regras.enlace', 64, 5);
  Cobrar(Regras, 'Ana', Regras.Lista([
    Regras.Novo('Item', [Regras.Texto('cadeira'), Regras.Inteiro(4), Regras.Dinheiro(189.90)]),
    Regras.Novo('Item', [Regras.Texto('mesa'), Regras.Inteiro(1), Regras.Dinheiro(640.40)])]));
  Cobrar(Regras, 'Rui', Regras.Lista([]));
  PrecoMedio(Regras, 100, 0);
  PrecoMedio(Regras, 100, 8);
end;

begin
{$IFDEF MSWINDOWS}
  { em um programa com janelas, o Lazarus já faz a primeira linha }
  SetMultiByteConversionCodePage(CP_UTF8);
  SetTextCodePage(Output, CP_UTF8);
  SetConsoleOutputCP(CP_UTF8);
{$ENDIF}
  try
    Executar;
  except
    on Erro: Exception do
    begin
      Writeln(Erro.Message);
      ExitCode := 1;
    end;
  end;
end.
