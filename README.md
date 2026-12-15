# RankIcons

**Português** | [English](README.en.md)

Ícones de ranking acima do nome dos personagens para **aCis 409** (Lineage II Interlude).

Os 3 melhores jogadores de cada ranking (**PvP**, **PK**, **Level** e **Online**) ganham um ícone acima do nome: PvP 1, PvP 2, PvP 3, e assim por diante. Todos os jogadores veem os ícones, não só o dono. O ranking é atualizado sozinho, e a configuração muda com o jogo rodando, sem reiniciar.

São duas partes:

| Parte | O que faz |
|---|---|
| **Servidor** (`server/RankIcons.diff`) | Calcula o top 3 de cada ranking e envia a lista para todos os jogadores. |
| **Cliente** (`client/RankIcons.dll`) | Lê essa lista e desenha os ícones acima do nome dos jogadores ranqueados. |

Não precisa mexer no `interface.u` nem em nenhum `.dat` ou `.utx`: os ícones ficam dentro da DLL.

---

## Como funciona

### Servidor

- A cada `refresh` minutos, o `RankIconManager` monta o top 3 de cada ranking:

  | Ranking | Ordem |
  |---|---|
  | `PVP` | pvp kills |
  | `PK` | pk kills |
  | `LEVEL` | level e, no mesmo level, experiência (vale para servidores com level acima de 80) |
  | `ONLINE` | tempo online total do personagem |

- Os jogadores offline entram com os valores gravados no banco. Os jogadores online entram com os valores atuais, mais novos que os do banco.
- GMs ficam de fora (`excludeGM`). Personagens banidos (access level negativo) nunca entram.
- Para entrar no ranking, o jogador precisa chegar ao mínimo do ranking (`min`).
- A lista é enviada a cada jogador ao entrar no mundo, e de novo para todos quando muda.
- Um jogador pode estar em mais de um ranking: ele ganha um ícone para cada um.

### Pacote `ExRankIcons`

`0xFE`, `H 0xA1`, `D 0x43494B52` ("RKIC"), e depois:

`C quantidade`, depois `quantidade` x { `S nome`, `C tipo` (0 PvP, 1 PK, 2 level, 3 online), `C posição` (1-3) }

O pacote leva o ranking inteiro. A DLL pega o pacote no `UNetworkHandler::AddNetworkQueue`, então a engine do cliente nunca o vê. Ele usa o mesmo sub-id do pacote do [ArmorGlow](https://github.com/felipeschustersc/ArmorGlow), com outra tag: os dois mods funcionam juntos.

### Cliente (`RankIcons.dll`)

- O `UCanvas::DrawTargetName` desenha o nome acima de cada personagem. A DLL engancha ele para saber de quem é o nome (`User::GetName`).
- O `UCanvas::DrawTextToCanvas` escreve o nome. Logo depois, a DLL desenha os ícones centralizados acima dele, e acima do título quando o personagem tem um.
- Os ícones (`dll/icons/*.png`) ficam embutidos na DLL. Cada um vira uma `UTexture` na primeira vez que aparece.
- A DLL é carregada pelo `l2.exe` pela tabela de imports. Fora essa entrada de import no `l2.exe`, nenhum arquivo do jogo é alterado.

---

## Requisitos

- aCis 409 (o diff foi feito sobre um 409 limpo; também aplica junto com o diff do ArmorGlow, em qualquer ordem).
- Cliente Interlude com o `Engine.dll` / `Core.dll` comuns.
- Windows 10/11 (a DLL usa o Universal C Runtime, que também existe no Windows 7/8 atualizado).

---

## Instalação

### 1. Servidor

Na pasta que contém `aCis_gameserver` e `aCis_datapack`:

```
git apply RankIcons.diff
```

Também dá para usar o Eclipse: *Team > Apply Patch* no workspace.

O patch:

| Arquivo | Mudança |
|---|---|
| `data/manager/RankIconManager.java` | novo: lê o XML, calcula e envia o ranking |
| `network/serverpackets/ExRankIcons.java` | novo: o pacote |
| `aCis_datapack/data/xml/rankIcons.xml` | novo: configuração |
| `Player.java` | `getTotalOnlineTime()`: tempo online com a sessão atual |
| `EnterWorld.java` | envia o ranking ao jogador |
| `GameServer.java` | carrega o manager na inicialização |
| `AdminReload.java` | `//reload rankicons` |

Compile o gameserver. Depois copie o `rankIcons.xml` para `gameserver/data/xml/` do seu servidor, se o seu build não fizer isso.

### 2. Cliente

1. Copie `client/RankIcons.dll` e `client/RankIcons.ini` para a pasta `system` do cliente.
2. Adicione a DLL na tabela de imports do `l2.exe`, para o jogo carregá-la ao abrir (precisa de Python 3 e `pip install pefile`):

   ```
   py -3 dll\tools\add_import.py "C:\caminho\do\cliente\system\l2.exe"
   ```

   - O script guarda uma cópia como `l2.exe.bak`.
   - Não muda nada se o import já existir.
   - Funciona também num `l2.exe` que já importa o `ArmorGlow.dll`.
   - No `l2.exe` original, cuja última seção (`.rsrc`) é só leitura, o script cria uma seção nova (`.rimp`) para a tabela de imports.
   - Distribua o `l2.exe` alterado para os seus jogadores, junto com a DLL: sem ela, o jogo não abre.

Também dá para carregar o `RankIcons.dll` com qualquer loader de DLL que o seu cliente já tenha. Nenhuma função precisa ser chamada; basta a DLL ser carregada.

---

## Configuração

### `data/xml/rankIcons.xml` (servidor)

```xml
<settings enabled="true" refresh="5" excludeGM="true"/>

<rank type="PVP" enabled="true" min="1"/>
<rank type="PK" enabled="true" min="1"/>
<rank type="LEVEL" enabled="true" min="1"/>
<rank type="ONLINE" enabled="true" min="60"/>
```

| Atributo | Significado |
|---|---|
| `enabled` (settings) | Liga/desliga o sistema. |
| `refresh` | Minutos entre duas atualizações do ranking. |
| `excludeGM` | `true` = só jogadores com access level 0 entram no ranking. |
| `type` | `PVP`, `PK`, `LEVEL` ou `ONLINE`. Sem a linha (ou com `enabled="false"`), o ranking não é usado. |
| `min` | Valor mínimo para entrar no ranking: kills para `PVP` e `PK`, level para `LEVEL`, minutos para `ONLINE`. Padrão `1`. |

Depois de editar, use **`//reload rankicons`** no jogo: a configuração é relida, o ranking é recalculado na hora e enviado a todos que estão online.

### `system/RankIcons.ini` (cliente)

| Chave | Significado |
|---|---|
| `Enabled` | `0` esconde os ícones neste cliente (relido a cada 2 segundos). O pacote do ranking continua sendo tratado pela DLL, então o login funciona normalmente. |
| `Order` | Rankings mostrados, do nome para cima (ou da esquerda para a direita com `Layout=1`). Tire um da lista para escondê-lo. Padrão `PvP,PK,Level,Online`. |
| `Layout` | `0` = ícones empilhados acima do nome, `1` = lado a lado. |
| `OffsetX`, `OffsetY` | Posição dos ícones, em pixels (`OffsetY` maior desce os ícones). |
| `Spacing` | Pixels entre dois ícones (negativo = sobrepostos). |
| `TitleLine` | Altura extra quando o personagem tem título, que fica acima do nome. |
| `Alpha` | Opacidade, 0-255. |
| `Log` | `1` = grava `system/RankIcons.log`. |

O jogo relê o `RankIcons.ini` a cada 2 segundos: dá para ajustar as posições com o jogo aberto. Ajuste o `OffsetY` num personagem sem título e o `TitleLine` depois, num personagem com título (`//set title Teste`).

---

## Trocando os ícones

Os ícones ficam em `dll/icons/`, um PNG por ranking e posição:

```
PvP_Rank1.png  PvP_Rank2.png  PvP_Rank3.png
PK_Rank1.png   PK_Rank2.png   PK_Rank3.png
Level_Rank1.png  Level_Rank2.png  Level_Rank3.png
Online_Rank1.png Online_Rank2.png Online_Rank3.png
```

Troque os PNG (com fundo transparente, de qualquer tamanho) e compile a DLL de novo. Um PNG que faltar deixa aquele ícone de fora.

---

## Compilando a DLL

Precisa do [zig](https://ziglang.org) (usado como compilador C para Windows 32 bits) e do Python 3 com `pip install pillow` (os PNG são embutidos na DLL).

```
cd dll
build.bat                                   (só compila o dll\RankIcons.dll)
build.bat "C:\caminho\do\cliente\system"    (compila e copia a DLL e o ini para lá)
```

Se o `zig` não estiver no `PATH`, defina a variável `ZIG` com o caminho completo do `zig.exe`.

| Caminho | Conteúdo |
|---|---|
| `src/main.c` | Entrada, `RankIcons.ini`, log, hook do pacote, hooks do nome, texturas e desenho. |
| `src/icons.h` | Pixels dos ícones, gerado pelo `tools/mk_icons.py` a partir de `icons/*.png`. |
| `tools/add_import.py` | Adiciona o `RankIcons.dll` na tabela de imports do `l2.exe`. |
| `minhook/` | MinHook, usado nos hooks de funções. |

---

## Problemas comuns

Coloque `Log=1` no `RankIcons.ini` e veja o `system/RankIcons.log`:

| Linha no log | Significado |
|---|---|
| `ready` | Todos os hooks estão no lugar. |
| `ranking received: N players` | O ranking chegou do servidor. |
| `icons loaded` | As texturas dos ícones foram criadas (no primeiro nome ranqueado na tela). |
| `export not found: ...` / `hook of ... failed` | O cliente tem outra versão do `Engine.dll` / `Core.dll`. |
| `texture without mip` / `unexpected mip` | A textura não pôde ser criada nesta versão do cliente; os ícones não aparecem. |

Se nenhum ícone aparecer, confira:

- o servidor tem jogadores no ranking: com `excludeGM="true"`, GMs não entram; cada ranking tem um mínimo (`min`);
- a linha `ranking received` aparece no log com mais de 0 jogadores;
- o `l2.exe` importa o `RankIcons.dll`: o arquivo de log precisa existir.

Um Critical Error em `UNetworkHandler::Tick` ao entrar no jogo quer dizer que o servidor enviou o pacote dos rankings e a DLL não foi carregada: sem ela, o cliente não sabe tratar esse pacote. Instale a DLL (passo 2 acima) ou desative o envio no servidor.

---

## Créditos

- [MinHook](https://github.com/TsudaKageyu/minhook), de Tsuda Kageyu (BSD 2-Clause, veja `dll/minhook/LICENSE.txt`). Alterado aqui para o `MH_EnableHook` percorrer só as threads do processo do jogo (`NtGetNextThread`), em vez de uma lista Toolhelp de todas as threads do sistema, que congelava o jogo por ~100 ms a cada hook.
