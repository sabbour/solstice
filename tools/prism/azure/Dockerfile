FROM pytorch/pytorch:2.5.1-cuda12.4-cudnn9-runtime
RUN pip install --no-cache-dir azure-identity==1.19.0 azure-storage-blob==12.24.0 \
    onnx==1.17.0 onnxruntime-gpu==1.20.2 numpy==2.1.3 torchaudio==2.5.1 demucs==4.0.1 soundfile==0.12.1
# The job has no reason to reach the internet at run time, so the models go in the image.
# The job user cannot read /root, so they go in shared folders.
ENV TORCH_HOME=/opt/torch
RUN python -c "from demucs.pretrained import get_model; get_model('htdemucs')" && chmod -R a+rX /opt/torch
# The app separates with this HTDemucs 6-stem ONNX model (MIT). See tools/prism/separation-model.json.
ENV PRISM_SEPARATION_MODEL=/opt/prism/models/htdemucs_6s_fp16weights.onnx
RUN mkdir -p /opt/prism/models && python -c "import hashlib, urllib.request; \
p = '/opt/prism/models/htdemucs_6s_fp16weights.onnx'; \
urllib.request.urlretrieve('https://huggingface.co/StemSplitio/htdemucs-6s-onnx/resolve/49df9b6989cf2150840ea65b0bef77a2e471b678/htdemucs_6s_fp16weights.onnx', p); \
assert hashlib.sha256(open(p, 'rb').read()).hexdigest() == '7ce55792e2231c93fbf92de95f5fd5b3a5e6c89f7db690dfd693e8f1dce56869'" \
    && chmod -R a+rX /opt/prism/models
WORKDIR /work
COPY runner.py /opt/prism/runner.py
ENTRYPOINT ["python", "-u", "/opt/prism/runner.py"]
