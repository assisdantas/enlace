{ Todo tipo que não é privado sai do Enlace para o Free Pascal e volta (testes/integracao.sh). }
program enderecos_lazarus;

{$MODE OBJFPC}{$H+}
{$IFDEF UNIX}{$LINKLIB c}{$ENDIF}

uses
  {$IFDEF MSWINDOWS}Windows, {$ENDIF}
  SysUtils, enlace;

procedure Recusado(const Regras: IEnlace; const Valor: IEnlaceValor; const Funcao: string);
begin
  try
    if Valor <> nil then
      Writeln(Valor.Endereco)
    else
      Writeln(Regras.Chamar(Funcao, []).Texto);
  except
    on Erro: EEnlace do
      Writeln(Erro.Codigo, ': ', Erro.Message);
  end;
end;

procedure Executar;
var
  Regras: IEnlace;
  Tipos, Valor, Outro, Segredo: IEnlaceValor;
  Campos: array of IEnlaceValor;
  K, C: Integer;
begin
  Regras := AbrirEnlace('enderecos/programa.enlace');
  Tipos := Regras.Chamar('tipos', []);
  for K := 0 to Tipos.Tamanho - 1 do
  begin
    Valor := Regras.Chamar(Tipos.Item(K).Item(0).Texto, []);
    Campos := nil;
    SetLength(Campos, Valor.Tamanho);
    for C := 0 to High(Campos) do
      Campos[C] := Valor.Campo(Valor.NomeDoCampo(C));
    Outro := Regras.Novo(Valor.Endereco, Campos);
    Writeln(Valor.Nome, ': ', Valor.Endereco, ', voltou ', Regras.Chamar(Tipos.Item(K).Item(1).Texto, [Outro]).Texto);
  end;
  Segredo := Regras.Chamar('vendas.p.segredo', []);
  Writeln(Segredo.Nome, ': ', Segredo.Campo('n').Texto, ', ', Regras.Chamar('m.prod.abrir', [Segredo]).Texto);
  Recusado(Regras, Segredo, '');
  Recusado(Regras, Tipos, '');
  Recusado(Regras, nil, 'vendas.p.Interno');
end;

begin
{$IFDEF MSWINDOWS}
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
