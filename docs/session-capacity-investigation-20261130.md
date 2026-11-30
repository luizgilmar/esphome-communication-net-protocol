# Rejeicao de comandos do NSPanel pelo HUB — 30/11/2026

## Evidencia instalada

Captura cover-commands-20261130-100356.log: NSPanel envia toggle para light/fitas_superior_meio (tx 6929688001067305674), toggle para light/spot_chuveiro (tx 6929688001067305675) e cycle para cover/persiana (tx 6929688001067305676). Todos retornam result=2/error=8, REMOTE_REJECTED. Consultas state/snapshot antes e depois retornam sucesso. HUB consultado por API somente de leitura: quartogian, MAC 34:85:18:40:CC:18, compilacao 2026-11-27 21:32:16 -0300. Usuario informa TX operante e estados recebidos no painel.

## Hipotese e limite de inferencia

RouteAdmission usa InboundReplayGuard com capacidade 8. A tabela de sessoes (source_id, source_boot_id) nao libera entradas; clear_source_session remove somente terminais e conserva watermark. Nova sessao com tabela cheia retorna FULL, mas sessao conhecida pode continuar admitida. State/snapshot passa por um caminho anterior ao gate. Isso e compativel com reinicios repetidos do painel e TX ainda operante, mas os logs instalados nao distinguem FULL de outras causas de rejeicao. Nao declarar confirmado o estado interno do HUB.

## Reproducao isolada

examples/session_capacity_runtime.yaml usa somente ESP32dev, logger e um componente de teste em tests/session_capacity_test. Nenhum WiFi, MQTT, API, executor, GPIO ou identificador real; nenhum upload automatico. Apos 15 segundos do setup, 13 verificacoes exercitam o header real de producao com uma origem conhecida e sete boots de outra origem. O oitavo novo boot desta ultima deve ser rejeitado FULL, a origem conhecida deve continuar aceita e duplicatas/pending devem permanecer protegidos. reproduction=CONFIRMED confirma o limite reproduzido, nao uma correcao nem a causa no HUB instalado.

Geracao ESPHome 2026.9.1 validada localmente. Compilacao completa e execucao em bancada ainda pendentes. Componente operacional nao alterado. Builds/caches fora do OneDrive. tools/compilar-session-capacity.ps1 apenas compila; perfil nao se destina ao HUB, TX ou NSPanel.

## Proxima decisao

A correcao precisara conciliar renovacao de sessao com bloqueio de mensagens antigas. Nao apagar tabelas automaticamente, aumentar capacidade como solucao definitiva, reiniciar o HUB para mascarar o problema ou liberar operacoes pendentes incertas. Antes de alterar a admissao operacional, obter reproducao executada e diagnostico que distinga o motivo da rejeicao.

## Resultado de bancada informado

Usuario executou na COM4, MAC A8:42:E3:C6:A2:5C, firmware compilado 2026-11-30 10:26:46 -0300: END passed=13 total=13 reproduction=CONFIRMED no_outputs=YES. Confirmado esgotamento com oito sessoes totais e emissor conhecido ainda admitido. Aviso de duracao 62 ms corresponde ao conjunto de logs de teste. Isso nao revela a tabela interna do HUB instalado.

## Modelo opt-in de renovacao — ainda sem adaptadores

Novo header verified_session_fence.h: fontes declaradas, boot do receptor nao nulo, desafio sequencial sem reutilizacao dentro do mesmo boot do receptor e confirmacao limitada por tempo. Repeticao de pedido do mesmo boot pendente reutiliza o desafio sem estender validade. Pedido isolado nao troca sessao ativa. Confirmacao antiga, destinatario/boot divergente ou desafio expirado nao troca sessao. Confirmacao repetida da sessao atual e idempotente. Protecao temporal por subtracao unsigned suporta wrap de millis.

InboundReplayGuard ganhou metodo opt-in release_fenced_session: exige que a fonte tenha sessao atual confirmada e que o boot a liberar nao seja o atual; se qualquer operacao antiga estiver pendente, nada e apagado. Somente sessao sem pendencias pode liberar terminais e watermark. Metodo antigo conserva comportamento. Nenhuma chamada operacional ao novo metodo e nenhum handler de desafio/confirmacao foi acrescentado aos transportes.

O modelo nao autentica o remetente. A integracao futura precisara autenticar ambas as fases, usar novo boot ID do receptor a cada inicializacao, aplicar a mesma cerca antes da admissao em MQTT e ESP-NOW, limitar consultas e retries, rejeitar confirmacoes antigas e so entao liberar sessoes antigas concluídas. Nao ativar apenas um transporte nem tratar whitelist de payload como prova adicional de identidade. Resultados pendentes precisam terminar antes da liberacao; a cerca nao cancela a execucao fisica.

Autoteste ampliado agrega casos em tests/session_capacity_test/verified_session_cases.h, mantendo reproducao original. Geracao ESPHome 2026.9.1 passou e cinco testes Python existentes passaram. Nova compilacao completa e execucao C++ ainda pendentes; compilador nativo do ambiente nao ficou disponivel. O perfil permanece exclusivo de bancada, sem rede ou saidas. Protecao instalada continua sem alteracao ate integrar/validar/publicar referencias fixas.

## Modelo executado e integracao preparada

Usuario executou em bancada a versao 2026-11-30 11:11:26 -0300: END passed=53 total=53 model=PASS no_outputs=YES. Log recebido no anexo 82b16596-eb1b-4746-8dde-2dc343096920. Confirmadas 100 renovacoes sem esgotar, rejeicao de provas antigas e preservacao de pending. Esta evidencia e do modelo, nao da integracao nos transportes.

Integracao agora opt-in: inbound.verified_sessions.sources no receptor e destinations[].session_registration no OutboundRuntime. As identidades continuam declarativas. Validacao exige as fontes MQTT configuradas e os peers ESP-NOW correspondentes com LMK; outros emissores preservam o comportamento legado. Campo de controle reservado protocol/session/v1 usa challenge e confirm/<receiver_boot_hex>/<nonce_hex>, dentro do limite existente de 47 caracteres de comando. Argumentos de atuadores nao mudaram. Resposta session/v1 usa 17 bytes, preservados pelo data_hex MQTT e pelos codecs binarios ESP-NOW. A sessao e compartilhada entre transportes no receptor.

Confirmacao libera somente sessoes cercadas sem pending; conclusao posterior de pending tenta liberar novamente. O emissor registra proativamente, usa tentativas limitadas entre retry_min e retry_max com variacao e espalhamento inicial; revalida em refresh. Rejeicao remota sem execucao agenda registro, mas nao repete a atuacao original. Enquanto nao registrado, somente consultas/controle de observacao existentes seguem; atuacoes opt-in ficam indisponiveis. A cerca protege apenas fontes habilitadas: emissores legados ainda precisam migracao posterior. Estado e volatil ao reiniciar o receptor, como a protecao de repeticao existente.

Perfis locais exclusivos de bancada: bancada-cc2/session-link-publisher.yaml (.21/MAC 10:06:1C:F5:BE:C4) e session-link-consumer.yaml (.67/MAC A8:42:E3:C6:A2:5C), ambos com cargas virtuais, topicos de comando bench/nspanel-session e autotestes em memoria. Nao usar perfis no HUB, TX ou NSPanel. Credenciais referenciadas da bancada sem copiar secrets. Build/cache fora do OneDrive. Nenhum envio, reset, acionamento ou publicacao realizado pelo agente.

Validacao local desta integracao: 106 testes Python do protocolo e 228 testes selecionados do NSPanel passaram; geracao ESPHome 2026.9.1 dos dois perfis passou. Compilacao completa, 68 verificacoes C++ (65 no perfil sem radio) e comunicacao de duas placas ainda pendentes. O autoteste imprime somente START, falhas e END por padrao para evitar saturar UART e perturbar o enlace; verbose_results habilita detalhes se necessario.

Proximas verificacoes: compilacao dos dois papeis; handshake MQTT, confirmacao por ESP-NOW apos troca de transporte, perda/reconexao MQTT, reinicios repetidos apenas do consumidor, receptor reiniciado e pedidos antigos. A transferencia real precisa demonstrar uma unica execucao por comando e nenhuma rajada. So depois preparar referencias Git fixas e perfis instalaveis. Sintoma do HUB instalado permanece investigado; a causa interna FULL ainda nao foi capturada diretamente.


Compilacao completa dos dois perfis concluida pelo usuario: publisher config 0x9f21a882, 2026-11-30 11:43:37 -0300, RAM 95544 (52.9%), imagem 957427 bytes; consumer config 0xa0c959ef, 2026-11-30 11:48:28 -0300, RAM 122016 (67.5%), imagem 936819 bytes. Hashes factory/OTA em session-link-builds-20261130.json. tools/session-link.ps1 permite check/upload/logs com MAC e hash antes de upload, sem execucao automatica pelo agente. Execucao de enlace ainda pendente.


## Primeira execucao do enlace

Log consumidor session-consumer-20261130-120943.log: READY inicial transport=3 (ESP-NOW), END passed=68 total=68 model=PASS. Entre 12:09:47 e 12:10:25 apareceram 411 avisos somando mais de quatro mil eventos inbound MQTT descartados. O contador e do backend nativo e inclui eventos de controle, nao apenas mensagens de topico. Depois os descartes cessaram; consultas e renovacoes periodicas MQTT retornaram sucesso. Amostra passiva posterior de 12 segundos recebeu 12 mensagens nos topicos limitados a bancada, majoritariamente retained; nao explica o pico inicial. Causa ainda pendente, nao mascarada por aumento de fila.

Captura anterior a reset manual: session-startup-watch-20261130-121512.log. Consumidor saiu, publicador permaneceu; consumidor nao voltou durante a janela. Usuario informa que desligar/religar recuperou. Sem atribuicao de causa de WiFi/boot ainda.

Log serial session-consumer-20261130-122123.log apos ciclo de alimentacao: novo conjunto de transacoes, challenge 12:22:17.275, confirm 12:22:17.589, READY por MQTT 12:22:17.899; END passed=68 total=68 model=PASS 12:22:26.725. Renovacao READY por MQTT 12:23:18.052. Sem novos avisos Dropped nesse log e no log API seguinte session-consumer-20261130-122324.log. Isso confirma registro da nova inicializacao, mas ainda nao atuações de carga virtual, queda MQTT ou reinicios repetidos.

Reutilizado o mesmo testar-direto.py, sem copiar o executor de testes: novo argumento --project aceita somente bancada.nspanel_direct v2 (padrao preservado) ou bancada.session_link v1, sempre com MAC e nome dos dois papeis. tools/testar-session-link.ps1 fixa este ultimo projeto e preserva logs em AppData. O teste manual usa somente cargas virtuais, confere ambas identidades antes de qualquer atuacao, nao grava nem reinicia placas e conserva a politica de parar em falha/inconclusivo sem repeticao automatica da atuacao. Execucao dessa etapa ainda pendente.


## Enlace real de duas placas — 27 casos aprovados

Log C:\Users\luizg\AppData\Local\esphome-session-link-test-2026.9.1\session-link-test-20261130-122653.log; SHA256 fde3a85a8a81bdc9cfd8b5bf2a7198ed05c9ccc52d983b96fea0f70e8faa4984. END passed=27 verdict=PASS. Atuacoes virtuais de iluminacao, brilho, cor, cover posicao/ciclo/stop externo, projecao sem polling, lease ESP-NOW e retorno MQTT passaram. No trecho: zero avisos Dropped inbound MQTT, zero rejeicoes de admissao/sessao, zero panic/stack overflow; 21 entradas de execucao do publicador com transacoes distintas, nenhuma repeticao registrada. Revalidacao READY transport=2 em t=25.474s e transport=3 em t=85.534s. O teste durou cerca de 120s.

Ainda pendente ciclo de alimentacao do consumidor APOS atuacoes para verificar no receptor a liberacao de metadados da sessao encerrada; o primeiro ciclo anterior ao teste nao demonstrava essa liberacao, pois consultas nao ocupam a tabela de replay. Pico inicial de descartes e falha de retorno apos reset manual permanecem sem causa determinada; ausencia no teste atual nao prova resolucao. Nenhuma atualizacao instalada nem publicacao feita nesta verificacao.


## Liberacao de sessao confirmada no receptor

Log session-publisher-20261130-123111.log: 12:31:28.434 Session confirmed source=snapshot-link-consumer transport=mqtt released=1. Publicador permaneceu ligado; nova inicializacao do consumidor apresenta transacoes iniciadas por 5028300746192504439, diferente da anterior. Consultas de estado por MQTT continuam com sucesso. Liberacao de uma sessao antiga observada no enlace real apos atuacoes. Falta confirmar atuacao da nova sessao: teste existente ganhou --scope post-reboot (wrapper -AfterReboot), que verifica identidades, sincronizacao, dois toggles virtuais com estados opostos e retorno ao estado inicial. Sem upload, reset ou repeticao automatica de atuacao em falha. Escopo completo anterior segue padrao.


## Atuacao apos renovacao real

C:\Users\luizg\AppData\Local\esphome-session-link-test-2026.9.1\session-link-test-20261130-123838.log; SHA256 dffa1c955346ef571fb9cfa5e1b94d0fd985a075ba75d9834ada98cc76df6c47. END passed=4 verdict=PASS scope=post-reboot. Nova sessao confirmada anteriormente com released=1 executou dois toggles da carga virtual e retornou ao estado inicial. Duas entradas de execucao no publicador com transacoes distintas; nenhum evento MQTT descartado nesse trecho. Nenhum novo firmware ou atuacao de carga instalada feito pelo agente. Proxima verificacao limitada: publicador reiniciado com consumidor mantido ligado, seguido do mesmo teste curto.


## Atuacao apos reinicio do receptor

C:\Users\luizg\AppData\Local\esphome-session-link-test-2026.9.1\session-link-test-20261130-124730.log; SHA256 c4a96b974f9fbb2b5631e1bfd588a6b8e63d8c945f456efc45016b399a5583c9. END passed=4 verdict=PASS scope=post-reboot. Usuario informa ciclo de alimentacao somente do publicador com consumidor mantido ligado. Duas atuacoes distintas registradas, retorno ao estado inicial, zero eventos MQTT descartados e zero rejeicoes de admissao/sessao nesse trecho. Assim, atuacao apos ciclo de alimentacao de cada lado foi exercitada no enlace real.

Esclarecimento posterior do usuario: no teste pelo botao RESET, COM4 desconectou e nao reconectou automaticamente; ao retirar/repor alimentacao funcionou corretamente. Registrar como observacao de USB/porta. A captura anterior tambem mostrou API do consumidor indisponivel na janela; nao concluir que a indisponibilidade de rede ficou explicada exclusivamente pela COM. Pico inicial de descartes continua sem causa determinada. Nenhuma alteracao de firmware especifica para esse sintoma foi introduzida.


## Compatibilidade Arduino/NeoPixelBus — correcao de compilacao

Log de compilacao real do HUB recebido no anexo 6671fc40-52f0-4bd9-9dbb-f1e1a493b0d3. Pacote e969541 e componente 6914098 corretos; main.cpp falhou porque Arduino Print.h define HEX como 16 e a constante local HEX no verified_session_codec.h era expandida pelo preprocessador. Os alvos anteriores eram ESP-IDF sem esse include Arduino, por isso nao capturaram o conflito.

Correcao limitada a renomear a constante local e sua referencia para hex_digits. Nenhuma alteracao de mensagem, sessao, binding, GPIO, calibracao ou biblioteca NeoPixelBus. Acrescentada translation unit tests/session_capacity_test/session_arduino_macro_compile.cpp, que define HEX=16 ANTES de incluir o header real e exige que a macro permaneça 16 depois. Ela sera compilada nos perfis de autoteste selecionados, sem acrescentar componente de teste ao HUB instalado.

Verificacao C++ local: o header publicado antigo produziu os mesmos dois erros com macro HEX; o header corrigido passou com Clang -cc1 e headers padrao do SDK ESP32-S3. Verificacao de sintaxe/expansao, nao compilacao completa do firmware HUB nem execucao Xtensa. Geracao do autoteste passou e 106 testes Python passaram. Compilacao real do HUB com a nova referencia ainda pendente. Avisos legados de formato em cc2_radio_diag.h nao foram alterados nesta correcao.
