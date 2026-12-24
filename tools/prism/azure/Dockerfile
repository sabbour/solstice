FROM pytorch/pytorch:2.5.1-cuda12.4-cudnn9-runtime
RUN pip install --no-cache-dir azure-identity==1.19.0 azure-storage-blob==12.24.0 \
    onnx==1.17.0 onnxruntime==1.20.1 numpy==2.1.3 torchaudio==2.5.1 demucs==4.0.1 soundfile==0.12.1
# The job has no reason to reach the internet at run time, so the HTDemucs weights go in the image.
# The job user cannot read /root, so the weights go in a shared folder.
ENV TORCH_HOME=/opt/torch
RUN python -c "from demucs.pretrained import get_model; get_model('htdemucs')" && chmod -R a+rX /opt/torch
WORKDIR /work
COPY runner.py /opt/prism/runner.py
ENTRYPOINT ["python", "-u", "/opt/prism/runner.py"]
