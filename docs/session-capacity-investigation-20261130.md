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
